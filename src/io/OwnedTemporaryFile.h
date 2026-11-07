#pragma once
#include <windows.h>
#include <filesystem>
#include <stop_token>
#include <string>

namespace aldibas {
std::wstring nativeFilePath(const std::filesystem::path& path);
enum class FilePublishPolicy { ReplaceExisting, PreserveExisting };
// Keeps the CREATE_NEW handle until destruction. Callers flush and close their
// duplicated writer before publishing. The borrowed owner handle stays open.
class OwnedTemporaryFile {
public:
    explicit OwnedTemporaryFile(std::filesystem::path path,bool readable=false);
    ~OwnedTemporaryFile();
    OwnedTemporaryFile(const OwnedTemporaryFile&)=delete;
    OwnedTemporaryFile& operator=(const OwnedTemporaryFile&)=delete;
    HANDLE handle() const {return handle_;}
    const std::filesystem::path& path() const {return path_;}
    bool published() const {return published_;}
    void publish(const std::filesystem::path& destination,FilePublishPolicy policy,std::stop_token stop={});
private:
    std::filesystem::path path_;
    HANDLE handle_{INVALID_HANDLE_VALUE};
    bool published_{};
};
}
