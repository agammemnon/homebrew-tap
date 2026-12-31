# frozen_string_literal: true

# Run with brew ruby test/resolve_download_strategy.rb. No network or GPU required.
require_relative "../lib/resolve_download_strategy"

class OfflineResolveDownload < ResolveDownloadStrategy
  Response = Struct.new(:stdout, :success?)
  VERSION = "21.2.2"
  ID = "b" * 32
  ZIP = "https://sw.blackmagicdesign.com/DaVinciResolve/v#{VERSION}/DaVinci_Resolve_#{VERSION}_Linux.zip?test=1".freeze

  attr_reader :requests, :downloads

  def initialize(result: ZIP, available: true, success: true)
    super("#{CATALOG}#DaVinci_Resolve_#{VERSION}_Linux.zip", "davinci-resolve-linux", VERSION)
    @result = Response.new(result, success)
    @available = available
    @requests = []
    @downloads = []
  end

  def check
    _fetch(url: url, resolved_url: url, timeout: 30)
  end

  private

  def curl_output(*args, **_kwargs)
    if args.last == CATALOG
      linux = [
        { product: "davinci-resolve-studio", downloadTitle: "DaVinci Resolve Studio #{VERSION}" },
        { product: "davinci-resolve", downloadTitle: "DaVinci Resolve #{VERSION} Beta 1" },
        { product: "davinci-resolve", downloadTitle: "DaVinci Resolve 21.2.20" },
      ]
      if @available
        linux << { product: "davinci-resolve", downloadTitle: "DaVinci Resolve #{VERSION} Update", downloadId: ID }
      end
      return Response.new(JSON.generate(downloads: [{ urls: {} }, { urls: { Linux: linux } }]), true)
    end

    raise "Wrong registration endpoint" if args.last != "#{ORIGIN}/api/register/us/download/#{ID}"

    @requests << JSON.parse(args.fetch(args.index("--data-binary") + 1))
    @result
  end

  def curl_download(*args, **options)
    raise "Signed URL was not redacted" unless options.fetch(:secrets).include?(args.last)

    @downloads << args.last
    nil
  end
end

strategy = OfflineResolveDownload.new
raise "Wrong ZIP name" if strategy.basename.to_s != "DaVinci_Resolve_21.2.2_Linux.zip"
raise "Unexpected registration during metadata lookup" unless strategy.requests.empty?

strategy.check
raise "Wrong registration data" if strategy.requests != [ResolveDownloadStrategy::REGISTRATION.transform_keys(&:to_s)]
raise "Wrong download" if strategy.downloads != [OfflineResolveDownload::ZIP]

invalid = [
  { available: false },
  { success: false },
  { result: "Bad Request" },
  { result: OfflineResolveDownload::ZIP.sub("https:", "http:") },
  { result: OfflineResolveDownload::ZIP.sub(".com/", ".com.example.org/") },
  { result: OfflineResolveDownload::ZIP.sub("sw.", "user@sw.") },
  { result: OfflineResolveDownload::ZIP.sub("Resolve_", "Resolve_Studio_") },
  { result: OfflineResolveDownload::ZIP.gsub("21.2.2", "21.1.2") },
]
invalid.each do |options|
  strategy = OfflineResolveDownload.new(**options)
  begin
    strategy.check
  rescue RuntimeError => e
    raise if e.message.exclude?("Blackmagic")
    raise "Unexpected file transfer" unless strategy.downloads.empty?
    raise "Registered an unavailable version" if options.key?(:available) && !strategy.requests.empty?

    next
  end
  raise "Accepted an invalid response: #{options.inspect}"
end
puts "Resolve download checks passed (offline)"
