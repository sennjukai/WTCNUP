#pragma once

#include <map>
#include <string>

namespace wtu {

// P2.17 local, read/write installed-state prototype.
// No Token, no Config/UI/download integration.
struct CommunityInstalledRecord {
    std::wstring release;
    std::wstring installed_at;
};

class CommunityInstalledState {
public:
    static CommunityInstalledState Load(const std::wstring& path);

    bool Get(const std::wstring& key, CommunityInstalledRecord& out) const;
    void Set(const std::wstring& key, CommunityInstalledRecord record);
    void Save(const std::wstring& path) const;

    const std::map<std::wstring, CommunityInstalledRecord>& records() const { return records_; }

private:
    std::map<std::wstring, CommunityInstalledRecord> records_;
};

}  // namespace wtu
