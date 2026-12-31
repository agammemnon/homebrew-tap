"""Deliver presets and final MP4 encoding for the current Resolve session."""
import contextlib
import ctypes
import errno
import fcntl
import json
import os
from pathlib import Path
import socket
import stat
import subprocess as sp
import sys
import tempfile
import threading
import uuid
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parent
# In single-clip MP4 presets Resolve ignores the disabled image sequence
# start-frame field, but preserves it in each queued job, including after a
# filename edit. Keep the supported codec, timecode and output path intact.
FORMATS = {
    "74210264": ("MP4 - H.264 + AAC", "h264", "ac707232-39ef-42ff-8713-5b2dbfa32772"),
    "74210265": ("MP4 - H.265 + AAC", "hevc", "10247f3c-729c-4074-bd10-3c583b821bb7"),
}


def report(message, alert=False):
    print(f"Resolve Deliver: {message}", file=sys.stderr, flush=True)
    if alert and os.getenv("DBUS_SESSION_BUS_ADDRESS") and Path("/usr/bin/notify-send").exists():
        with contextlib.suppress(OSError, sp.SubprocessError):
            sp.run(["/usr/bin/notify-send", "--", "DaVinci Resolve export", message], timeout=5)


def rewrite(path, before, after):
    """Replace a preset list only if Resolve hasn't concurrently edited it."""
    if path.is_symlink() or not path.is_file() and path.exists():
        raise ValueError("Non-regular preset list")
    mode = stat.S_IMODE(path.stat().st_mode) & 0o777 if path.exists() else 0o600
    fd, tmp = tempfile.mkstemp(dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(after)
            os.fchmod(fd, mode)
            f.flush()
            os.fsync(fd)
        if (path.read_bytes() if path.exists() else None) != before:
            raise RuntimeError("Preset list changed during launch")
        os.replace(tmp, path)
    finally:
        Path(tmp).unlink(missing_ok=True)


def parse(data):
    doc = ET.fromstring(data, parser=ET.XMLParser(target=ET.TreeBuilder(insert_comments=True)))
    if doc.tag != "SmDeliverPresetList" or doc.find("PresetList") is None:
        raise ValueError("Unrecognized Deliver preset list")
    return doc, doc.find("PresetList")


def serialize(doc, data):
    # Keep the application version comment above the root node.
    prefix = data[:data.index(b"<SmDeliverPresetList")]
    return prefix + ET.tostring(doc, encoding="utf-8") + b"\n"


@contextlib.contextmanager
def presets(library):
    path = library / "Settings" / "DeliverPresetList.xml"
    path.parent.mkdir(parents=True, exist_ok=True)
    lock = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY)
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if path.is_symlink() or path.exists() and not path.is_file():
            raise ValueError("Unsafe preset list")
        original = path.read_bytes() if path.exists() else None
        blank = (f'<?xml version="1.0" encoding="UTF-8"?>\n'
                 f'<SmDeliverPresetList DbId="{uuid.uuid4()}"><FieldsBlob/>'
                 '<PresetList/></SmDeliverPresetList>\n').encode()
        data = original if original is not None else blank
        doc, items = parse(data)
        names = {item.findtext("DbKey") for item in items}
        added = set()
        for tag, (name, _, uid) in FORMATS.items():
            if name in names:
                continue
            record = ET.parse(ROOT / "deliver.xml").getroot()
            record.set("DbId", uid)
            record.find("RecordClipStartFrame").text = tag
            element = ET.SubElement(items, "Element")
            ET.SubElement(element, "DbKey").text = name
            ET.SubElement(element, "DbVal").append(record)
            added.add((name, uid, tag))
        installed = serialize(doc, data)
        if added:
            rewrite(path, original, installed)
        try:
            yield
        finally:
            if added and path.is_file() and not path.is_symlink():
                current = path.read_bytes()
                if current == installed:
                    rewrite(path, current, data)
                else:
                    # Preserve other presets created or edited in this session.
                    doc, items = parse(current)
                    for item in list(items):
                        record = item.find("DbVal/SyRecordInfo")
                        if record is not None and (item.findtext("DbKey"), record.get("DbId"),
                                                   record.findtext("RecordClipStartFrame")) in added:
                            items.remove(item)
                    rewrite(path, current, serialize(doc, current))
    finally:
        os.close(lock)


def probe(fd):
    result = sp.run([ROOT / "ffprobe", "-v", "error", "-of", "json", "-show_entries",
                     "stream=codec_type,codec_name,pix_fmt,width,height,avg_frame_rate,nb_frames,channels,sample_rate,duration",
                     f"/proc/self/fd/{fd}"], check=True, capture_output=True, pass_fds=(fd,), timeout=45)
    return {s["codec_type"]: s for s in json.loads(result.stdout)["streams"]}


def verify(streams, result, codec):
    vid, aud = streams["video"], streams.get("audio")
    video, audio = result["video"], result.get("audio")
    expected = "yuv420p" if codec == "h264" else "yuv420p10le"
    if (video["codec_name"] != codec or video["pix_fmt"] != expected or
            any(vid[k] != video[k] for k in ("width", "height", "avg_frame_rate", "nb_frames"))):
        raise ValueError("Failed video verification")
    if aud and (not audio or audio["codec_name"] != "aac" or audio["channels"] != aud["channels"]
                or abs(float(audio["duration"]) - float(aud["duration"])) > 0.05):
        raise ValueError("Failed audio verification")


def encode(source, out, codec, streams):
    avc = codec == "h264"
    software = (["libx264", "-crf", "17", "-pix_fmt", "yuv420p"] if avc else
                ["libx265", "-crf", "19", "-pix_fmt", "yuv420p10le",
                 "-x265-params", "log-level=error:pools=6"])
    sound = (["-map", "0:a:0", "-c:a", "aac", "-b:a", "256k"] if "audio" in streams else ["-an"])
    tag = [] if avc else ["-tag:v", "hvc1"]

    def attempt(exe, settings):
        # Keep the complete intermediate open across retries. A failed NVENC
        # pass may already have written an MP4 header or several frames.
        os.ftruncate(out, 0)
        # This private FFmpeg links its codecs statically. Use the host ELF
        # loader for its libc and driver search path. Homebrew's ld.so may
        # not see libcuda on image-based Linux. Leave stock FFmpeg alone.
        loader = Path("/lib64/ld-linux-x86-64.so.2")
        command = [ROOT / exe]
        if exe == "ffmpeg-nv" and loader.is_file():
            command = [loader, "--inhibit-rpath", "", *command]
        sp.run([*command, "-hide_banner", "-v", "error", "-nostdin", "-xerror", "-y",
                "-threads", "4", "-i", f"/proc/self/fd/{source}", "-map", "0:v:0", *sound,
                "-c:v", *settings, *tag, "-fps_mode", "passthrough",
                "-map_metadata", "-1", "-map_chapters", "-1", "-write_tmcd", "0",
                "-movflags", "+faststart", "-f", "mp4", f"/proc/self/fd/{out}"],
               pass_fds=(source, out), check=True)
        verify(streams, probe(out), codec)
        if os.getenv("DAKOTA_TRACE"):
            report(f"Verified {settings[0]}")
        return settings[0]

    if os.getenv("DAKOTA_RESOLVE_CPU") != "1" and os.access("/dev/nvidiactl", os.R_OK | os.W_OK):
        try:
            return attempt("ffmpeg-nv", [f"{codec}_nvenc", "-preset", "p5", "-tune", "hq",
                                         "-rc", "vbr", "-b:v", "0", "-cq", "17" if avc else "19",
                                         "-pix_fmt", "nv12" if avc else "p010le"])
        except (OSError, sp.SubprocessError, KeyError, ValueError) as exc:
            report(f"NVENC unavailable or invalid ({exc}). Retrying {codec} on CPU.")
    return attempt("ffmpeg", [*software, "-threads:v", "8", "-preset", "fast"])


def publish(tmp, dest):
    # On Linux RENAME_NOREPLACE is atomic even if another job finishes first.
    rename = ctypes.CDLL(None, use_errno=True).renameat2
    for number in range(1, 10001):
        target = dest if number == 1 else dest.with_name(f"{dest.stem} ({number}){dest.suffix}")
        if rename(-100, os.fsencode(tmp), -100, os.fsencode(target), 1) == 0:
            return target
        err = ctypes.get_errno()
        if err != errno.EEXIST:
            raise OSError(err, os.strerror(err))
    raise FileExistsError(dest)


def render_job(job, dest):
    """Only stage the file named by a current single-clip APV job with our preset tag."""
    if job.parent.name != "Batch Renders" or not job.is_file() or job.is_symlink():
        return None
    try:
        if job.stat().st_size > 2**20:
            return None
        entry = ET.parse(job).getroot()
    except (OSError, ET.ParseError):
        return None
    tag = entry.findtext("RecordClipStartFrame")
    if (entry.tag != "SyRecordInfo" or tag not in FORMATS
            or entry.findtext("UseRecordClipStartFrame") != "false"
            or entry.findtext("Status") != "RENDERING"
            or entry.findtext("RecordMode") != "RECORD_MODE_NONE"
            or entry.findtext("RecordFormatType") != "mp4"
            or entry.findtext("RecordFormatSubType") != "apvi_422_10"):
        return None
    # Resolve 21.2 serializes RenderFilePath as a Qt QString in FieldsBlob.
    # Require an exact match, including the length, even during other file I/O.
    value = str(dest).encode("utf-16-be")
    key = "RenderFilePath".encode("utf-16-be") + b"\0\0\0\x0a\0"
    # Custom Export may inherit the disabled start frame. It drops the
    # custom-preset icon, so require both markers to be present.
    icon = "CustomPresetIconId".encode("utf-16-be") + b"\0\0\0\x02\0\0\0\0\x01"
    try:
        blob = bytes.fromhex(entry.findtext("FieldsBlob") or "")
    except ValueError:
        return None
    if icon not in blob or key + len(value).to_bytes(4, "big") + value not in blob:
        return None
    return entry


def finish(fd, movie, dest, entry):
    _, codec, _ = FORMATS[entry.findtext("RecordClipStartFrame")]
    info = os.fstat(fd)
    if (not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid() or info.st_nlink != 1
            or not os.path.samestat(info, movie.lstat())):
        raise ValueError("Staging file was replaced")
    frames = int(entry.findtext("RecordTotalFrame"))
    streams = probe(fd)
    vid, aud = streams["video"], streams.get("audio")
    if (frames <= 0 or vid["codec_name"] != "apv" or int(vid["nb_frames"]) != frames
            or (not aud and entry.findtext("RecordAudioEnabled") == "true")):
        raise ValueError("Incomplete render or missing audio")
    out, tmp = tempfile.mkstemp(dir=movie.parent, prefix=".resolve-", suffix=".partial")
    try:
        encode(fd, out, codec, streams)
        os.fsync(out)
        if not os.path.samestat(os.fstat(out), os.lstat(tmp)):
            raise ValueError("Temporary output was replaced")
        target = publish(tmp, dest)
        report(f"Saved {target}", alert=target != dest)
    finally:
        os.close(out)
        Path(tmp).unlink(missing_ok=True)


def identity(fd):
    st = os.fstat(fd)
    return st.st_dev, st.st_ino


def serve(channel):
    staged = {}
    try:
        with channel:
            serve_jobs(channel, staged)
    except (ConnectionResetError, BrokenPipeError):
        pass
    finally:
        for key, (movie, _, _) in staged.items():
            with contextlib.suppress(OSError):
                info = movie.lstat()
                if (info.st_dev, info.st_ino) == key:
                    movie.unlink()


def serve_jobs(channel, staged):
    while True:
        data, fds, _, _ = socket.recv_fds(channel, 8192, 1, socket.MSG_CMSG_CLOEXEC)
        if not data:
            return
        try:
            if not fds:
                job, path, _ = data.split(b"\0")
                dest = Path(os.fsdecode(path))
                entry = render_job(Path(os.fsdecode(job)), dest)
                if entry is None:
                    channel.sendall(b"P")
                    continue
                fd, tmp = tempfile.mkstemp(dir=dest.parent, prefix=".resolve-", suffix=".mp4")
                try:
                    staged[identity(fd)] = (Path(tmp), dest, entry)
                    socket.send_fds(channel, [b"1"], [fd])
                finally:
                    os.close(fd)
                continue
            if data != b"C" or len(fds) != 1:
                raise ValueError("Unexpected render message")
            fd = fds[0]
            movie, dest, entry = staged.pop(identity(fd))
            try:
                finish(fd, movie, dest, entry)
            finally:
                if movie.exists() and os.path.samestat(os.fstat(fd), movie.lstat()):
                    movie.unlink()
            channel.sendall(b"1")
        except (ConnectionResetError, BrokenPipeError):
            raise
        except Exception as exc:
            report(f"MP4 export failed. {exc}", alert=True)
            channel.sendall(b"0")
        finally:
            for fd in fds:
                os.close(fd)


@contextlib.contextmanager
def integration():
    library = Path.home() / ".local/share/DaVinciResolve/Resolve Project Library/Resolve Projects"
    with contextlib.ExitStack() as stack:
        try:
            stack.enter_context(presets(library))
        except (ValueError, OSError, RuntimeError, ET.ParseError) as exc:
            report(f"Presets unavailable. {exc}")
            yield None
            return
        server, client = socket.socketpair(type=socket.SOCK_SEQPACKET)
        with client:
            worker = threading.Thread(target=serve, args=(server,), daemon=True)
            worker.start()
            try:
                yield client
            finally:
                client.close()
                worker.join(timeout=2)
