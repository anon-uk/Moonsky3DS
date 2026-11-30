#include "core/http_client.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <curl/curl.h>

namespace moonsky {

namespace {

struct StringWriteCtx {
    std::string* out;
    size_t maxBytes;
};

struct BinaryWriteCtx {
    std::vector<uint8_t>* out;
    size_t maxBytes;
};

size_t writeStringCb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t total = size * nmemb;
    auto* ctx = static_cast<StringWriteCtx*>(userdata);
    if (!ctx || !ctx->out) return 0;
    if (ctx->out->size() + total > ctx->maxBytes) return 0;
    ctx->out->append(ptr, total);
    return total;
}

size_t writeBinaryCb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t total = size * nmemb;
    auto* ctx = static_cast<BinaryWriteCtx*>(userdata);
    if (!ctx || !ctx->out) return 0;
    if (ctx->out->size() + total > ctx->maxBytes) return 0;
    const auto* bytes = reinterpret_cast<const uint8_t*>(ptr);
    ctx->out->insert(ctx->out->end(), bytes, bytes + total);
    return total;
}

size_t headerCb(char* buffer, size_t size, size_t nitems, void* userdata) {
    size_t total = size * nitems;
    auto* map = static_cast<std::map<std::string, std::string>*>(userdata);
    if (!map) return total;
    std::string line(buffer, total);
    size_t colon = line.find(':');
    if (colon != std::string::npos) {
        std::string key = line.substr(0, colon);
        std::string val = line.substr(colon + 1);
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) {
            return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        });
        while (!val.empty() && (val.front() == ' ' || val.front() == '\t')) val.erase(val.begin());
        while (!val.empty() && (val.back() == '\r' || val.back() == '\n' || val.back() == ' ')) val.pop_back();
        (*map)[key] = val;
    }
    return total;
}

} // namespace

void HttpClient::globalInit() {
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

void HttpClient::globalCleanup() {
    curl_global_cleanup();
}

HttpClient::HttpClient() = default;
HttpClient::~HttpClient() = default;

std::string HttpClient::urlEncode(const std::string& value) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 3 / 2);
    for (unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

HttpResponse HttpClient::get(const std::string& url,
                             const std::map<std::string, std::string>& headers) {
    return perform("GET", url, nullptr, 0, "", headers, nullptr, 4 * 1024 * 1024);
}

HttpResponse HttpClient::postJson(const std::string& url,
                                  const std::string& jsonBody,
                                  const std::map<std::string, std::string>& headers) {
    return perform("POST", url, jsonBody.data(), jsonBody.size(),
                   "application/json", headers, nullptr, 4 * 1024 * 1024);
}

HttpResponse HttpClient::postBinary(const std::string& url,
                                    const std::vector<uint8_t>& data,
                                    const std::string& contentType,
                                    const std::map<std::string, std::string>& headers) {
    return perform("POST", url, data.data(), data.size(),
                   contentType, headers, nullptr, 4 * 1024 * 1024);
}

HttpResponse HttpClient::downloadBytes(const std::string& url,
                                       std::vector<uint8_t>& outBytes,
                                       size_t maxBytes) {
    outBytes.clear();
    return perform("GET", url, nullptr, 0, "", {}, &outBytes, maxBytes);
}

HttpResponse HttpClient::perform(const std::string& method,
                                 const std::string& url,
                                 const void* bodyData,
                                 size_t bodySize,
                                 const std::string& contentType,
                                 const std::map<std::string, std::string>& headers,
                                 std::vector<uint8_t>* binaryOut,
                                 size_t maxBytes) {
    HttpResponse resp;
    CURL* curl = curl_easy_init();
    if (!curl) {
        resp.error = "Failed to initialize libcurl handle";
        return resp;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Moonsky3DS/1.0 (Nintendo 3DS; ATProto)");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "gzip, deflate");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSec_);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    if (verifyTls_) {
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
        if (!caBundlePath_.empty()) {
            FILE* f = std::fopen(caBundlePath_.c_str(), "rb");
            if (f) {
                std::fclose(f);
                curl_easy_setopt(curl, CURLOPT_CAINFO, caBundlePath_.c_str());
            }
        }
    } else {
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    }

    struct curl_slist* hdrList = nullptr;
    if (!contentType.empty()) {
        std::string ct = "Content-Type: " + contentType;
        hdrList = curl_slist_append(hdrList, ct.c_str());
    }
    for (const auto& kv : headers) {
        std::string line = kv.first + ": " + kv.second;
        hdrList = curl_slist_append(hdrList, line.c_str());
    }
    if (hdrList) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrList);
    }

    if (method == "POST") {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, bodyData ? bodyData : "");
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(bodySize));
    }

    StringWriteCtx strCtx{&resp.body, maxBytes};
    BinaryWriteCtx binCtx{binaryOut, maxBytes};
    if (binaryOut) {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeBinaryCb);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &binCtx);
    } else {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeStringCb);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &strCtx);
    }

    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, headerCb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &resp.headers);

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        resp.error = curl_easy_strerror(res);
    } else {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &resp.statusCode);
    }

    if (hdrList) curl_slist_free_all(hdrList);
    curl_easy_cleanup(curl);
    return resp;
}

} // namespace moonsky
