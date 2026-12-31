"""Offline smoke test using the helpers built by resolve_linux.sh."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest import mock
import xml.etree.ElementTree as ET

support = Path(sys.argv[1]).resolve()
src = Path(sys.argv[2]).resolve()
sys.path.insert(0, str(support))
import deliver

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    library = root / "Test library"
    settings = library / "Settings" / "DeliverPresetList.xml"
    settings.parent.mkdir(parents=True)
    personal = (b'<?xml version="1.0"?>\n<!-- user -->\n<SmDeliverPresetList><PresetList>'
                b'<Element><DbKey>Personal</DbKey></Element></PresetList></SmDeliverPresetList>')
    settings.write_bytes(personal)
    with deliver.presets(library):
        tree, items = deliver.parse(settings.read_bytes())
        assert [i.findtext("DbKey") for i in items] == [
            "Personal", "MP4 - H.264 + AAC", "MP4 - H.265 + AAC"]
    assert settings.read_bytes() == personal
    with deliver.presets(library):
        tree, items = deliver.parse(settings.read_bytes())
        ET.SubElement(ET.SubElement(items, "Element"), "DbKey").text = "New"
        settings.write_bytes(ET.tostring(tree))
    assert [i.findtext("DbKey") for i in deliver.parse(settings.read_bytes())[1]] == ["Personal", "New"]

    job = root / "Batch Renders" / "a0cadbfd-8f61-43cb-b380-70764ea4b7af.xml"
    job.parent.mkdir()
    dest = root / "テスト #2.mp4"
    encoded = str(dest).encode("utf-16-be")
    field = ("RenderFilePath".encode("utf-16-be") + b"\0\0\0\x0a\0"
             + len(encoded).to_bytes(4, "big") + encoded)
    icon = "CustomPresetIconId".encode("utf-16-be") + b"\0\0\0\x02\0\0\0\0\x01"
    for tag, (_, codec, _) in deliver.FORMATS.items():
        entry = ET.parse(support / "deliver.xml")
        entry.find("RecordClipStartFrame").text = tag
        entry.find("Status").text = "RENDERING"
        entry.find("FieldsBlob").text = field.hex()
        entry.write(job)
        assert deliver.render_job(job, dest) is None  # switched to Custom Export
        entry.find("FieldsBlob").text = (field + icon).hex()
        entry.write(job)
        assert deliver.render_job(job, dest) is not None
        assert deliver.render_job(job, dest.with_suffix("")) is None
        entry.find("Status").text = "CANCELLED"
        entry.write(job)
        assert deliver.render_job(job, dest) is None

        with src.open("rb") as source, (root / "out.mp4").open("w+b") as output:
            info = deliver.probe(source.fileno())
            encoder = deliver.encode(source.fileno(), output.fileno(), codec, info)
            if os.getenv("EXPECT_NVENC"):
                assert encoder == codec + "_nvenc"
            if os.getenv("DAKOTA_RESOLVE_CPU") == "1" or os.getenv("EXPECT_CPU"):
                assert encoder == ("libx264" if codec == "h264" else "libx265")
            streams = deliver.probe(output.fileno())
            assert streams["video"]["codec_name"] == codec
            assert streams["video"]["nb_frames"] == info["video"]["nb_frames"]
            assert streams["audio"]["codec_name"] == "aac"
            assert streams["audio"]["channels"] == 2
        subprocess.run([support / "ffmpeg", "-v", "error", "-nostdin", "-xerror", "-i",
                        output.name, "-f", "null", "-"], check=True)
        print(f"Verified {codec} + AAC with {encoder}")

    # Simulate NVENC failing after it has already written part of an MP4.
    # The next pass must start with an empty output on the same descriptor.
    run = subprocess.run
    attempts = []

    def fail_late(args, **kwargs):
        if "-c:v" in args:
            name = args[args.index("-c:v") + 1]
            attempts.append(name)
            assert os.stat(args[-1]).st_size == 0
            if name.endswith("_nvenc"):
                Path(args[-1]).write_bytes(b"incomplete")
                raise subprocess.CalledProcessError(1, args)
        return run(args, **kwargs)

    with src.open("rb") as source, (root / "retry.mp4").open("w+b") as retry:
        with mock.patch.dict(os.environ, DAKOTA_RESOLVE_CPU="0"), \
                mock.patch.object(os, "access", return_value=True), \
                mock.patch.object(subprocess, "run", side_effect=fail_late):
            assert deliver.encode(source.fileno(), retry.fileno(), "h264", info) == "libx264"
        assert attempts == ["h264_nvenc", "libx264"]
        deliver.verify(info, deliver.probe(retry.fileno()), "h264")
    print("Verified software retry after a partial hardware encode")

    dest.write_bytes(b"existing")
    assert deliver.publish(output.name, dest) == root / "テスト #2 (2).mp4"
    assert dest.read_bytes() == b"existing"

    # Simulate a cancelled writer. Exercise the actual loader hook, job
    # selection, private descriptor exchange and incomplete-file cleanup.
    bindir = root / "bin"
    bindir.mkdir()
    (bindir / "resolve").symlink_to(sys.executable)
    os.environ["HOME"] = directory
    os.environ.pop("DBUS_SESSION_BUS_ADDRESS", None)
    entry.find("Status").text = "RENDERING"
    entry.write(job)
    with deliver.integration() as sock:
        assert sock is not None
        env = dict(os.environ, RESOLVE_INSTALL_LOCATION=directory, DAKOTA_DELIVER_FD=str(sock.fileno()),
                   LD_PRELOAD=str(support / "mp4-path.so"))
        code = """
import errno, os, sys
open(sys.argv[1] + '.resolve.new.test', 'wb').close()
fd = os.open(sys.argv[2], os.O_WRONLY | os.O_CREAT | os.O_TRUNC)
os.write(fd, b'cancelled')
try:
    os.close(fd)
except OSError as exc:
    assert exc.errno == errno.EIO
else:
    raise AssertionError('partial render accepted')
"""
        result = subprocess.run([sys.executable, "-I", "-c", code, job, dest], env=env,
                                pass_fds=(sock.fileno(),), timeout=15)
        result.check_returncode()
    assert dest.read_bytes() == b"existing"
    assert not list(root.glob(".resolve-*"))
    print("Verified preset isolation, cancellation and late output collision")
