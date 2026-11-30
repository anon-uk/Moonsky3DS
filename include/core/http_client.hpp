#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace moonsky {

struct HttpResponse {
    long statusCode = 0;
    std::string body;
    std::map<std::string, std::string> headers;
    std::string error;

    bool ok() const { return error.empty() && statusCode >= 200 && statusCode < 300; }
};

class HttpClient {
public:
    static void globalInit();
    static void globalCleanup();

    HttpClient();
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    void setCaBundlePath(const std::string& path) { caBundlePath_ = path; }
    void setVerifyTls(bool verify) { verifyTls_ = verify; }
    void setTimeoutSeconds(long timeoutSec) { timeoutSec_ = timeoutSec; }

    HttpResponse get(const std::string& url,
                     const std::map<std::string, std::string>& headers = {},
                     const std::atomic<bool>* cancelFlag = nullptr);

    HttpResponse postJson(const std::string& url,
                          const std::string& jsonBody,
                          const std::map<std::string, std::string>& headers = {});

    HttpResponse postBinary(const std::string& url,
                            const std::vector<uint8_t>& data,
                            const std::string& contentType,
                            const std::map<std::string, std::string>& headers = {});

    HttpResponse downloadBytes(const std::string& url,
                               std::vector<uint8_t>& outBytes,
                               size_t maxBytes = 4 * 1024 * 1024,
                               const std::atomic<bool>* cancelFlag = nullptr);

    HttpResponse downloadFile(const std::string& url,
                              const std::string& destPath,
                              std::function<void(uint64_t dlNow, uint64_t dlTotal)> progressCb = nullptr);

    static std::string urlEncode(const std::string& value);

private:
    void* curlHandle_ = nullptr; // Persistent CURL* for HTTP/TLS keep-alive reuse!
    bool caChecked_ = false;
    bool caExists_ = false;
    std::string caBundlePath_ = "romfs:/cacert.pem";
    bool verifyTls_ = true;
    long timeoutSec_ = 20;

    HttpResponse perform(const std::string& method,
                         const std::string& url,
                         const void* bodyData,
                         size_t bodySize,
                         const std::string& contentType,
                         const std::map<std::string, std::string>& headers,
                         std::vector<uint8_t>* binaryOut,
                         size_t maxBytes,
                         const std::atomic<bool>* cancelFlag = nullptr);
};

} // namespace moonsky
