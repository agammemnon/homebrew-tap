# frozen_string_literal: true

require "download_strategy"
require "json"

# Blackmagic returns a signed URL in the response body, not an HTTP redirect.
# Resolve it only on a cache miss. The catalog URL with a version fragment is
# the stable cache key. Never put an expiring URL in the cask or its receipt.
class ResolveDownloadStrategy < CurlDownloadStrategy
  ORIGIN = "https://www.blackmagicdesign.com"
  CATALOG = "#{ORIGIN}/api/support/us/downloads.json".freeze

  # A non-personal package identity, using a reserved example domain and
  # fictional 555 number. No user profile, Cloud account or saved cookies.
  REGISTRATION = {
    firstname: "Homebrew", lastname: "Linux", email: "resolve@example.com",
    phone: "202-555-0145", country: "us", state: "DC", city: "Washington",
    street: "-", zip: "20001", product: "DaVinci Resolve"
  }.freeze

  private

  # HEAD on the public URL would measure the JSON index, not the ZIP.
  def resolve_url_basename_time_file_size(url, timeout: nil)
    [url, "DaVinci_Resolve_#{version}_Linux.zip", nil, nil, nil, false]
  end

  def download_id
    response = curl_output("--fail", "--compressed", CATALOG, timeout: 60)
    raise "Blackmagic release catalog unavailable" unless response.success?

    titles = ["DaVinci Resolve #{version}", "DaVinci Resolve #{version} Update"]
    JSON.parse(response.stdout).fetch("downloads").each do |release|
      Array(release.dig("urls", "Linux")).each do |item|
        next if item["product"] != "davinci-resolve"
        next unless titles.include?(item["downloadTitle"])

        id = item.fetch("downloadId")
        return id if /\A[0-9a-f]{32}\z/.match?(id)
      end
    end
    raise "Blackmagic does not list DaVinci Resolve #{version} Free for Linux"
  end

  def _fetch(url:, resolved_url:, timeout:)
    id = download_id
    response = curl_output("--fail", "--compressed", "--header", "Content-Type: application/json",
                           "--header", "Accept: application/json, text/plain, */*",
                           "--header", "Origin: #{ORIGIN}", "--referer", "#{ORIGIN}/support/download/#{id}/Linux",
                           "--data-binary", JSON.generate(REGISTRATION), "#{ORIGIN}/api/register/us/download/#{id}",
                           timeout: 60, retries: 0, user_agent: :fake)
    raise "Blackmagic declined the Resolve Free registration request" unless response.success?

    uri = URI.parse(response.stdout.strip)
    trusted = uri.is_a?(URI::HTTPS) && uri.host&.end_with?(".blackmagicdesign.com") && !uri.userinfo &&
              uri.port == 443 && uri.path.end_with?("/DaVinci_Resolve_#{version}_Linux.zip")
    raise "Blackmagic did not provide the expected Resolve Free Linux ZIP" unless trusted

    archive = uri.to_s
    curl_download("--proto", "=https", archive, to: temporary_path, secrets: [archive], timeout:, try_partial: true)
  rescue URI::InvalidURIError
    raise "Invalid download response from Blackmagic", cause: nil
  end
end
