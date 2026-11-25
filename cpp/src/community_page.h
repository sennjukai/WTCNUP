#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace wtu {

class CommunityIndex;

// Phase 3.1 is deliberately UI-only. All project/submission records below are
// synthetic local samples and must never be presented as real GitHub data.
enum class CommunitySection { Browse, MySubmissions, Submit };

enum class CommunityDataSource { Mock, Local, CommunityIndex };

enum class CommunityStatusFilter { All, Available, Maintenance, Archived };

enum class CommunityPageStatus { Normal, Loading, Empty, Error, Offline };

enum class CommunitySubmissionStatus {
    Draft,
    Submitted,
    Validating,
    ChangesRequested,
    Approved,
    Published,
    Rejected,
};

struct CommunityProjectFile {
    std::wstring path;
    std::wstring size;
    std::wstring sha256;
};

struct CommunityProject {
    std::wstring project_id;
    std::wstring name;
    std::wstring author;
    std::wstring version;
    std::wstring updated;
    std::wstring status;
    std::wstring summary;
    std::wstring changelog;
    std::vector<std::wstring> supported_types;
    bool mock = true;
    std::vector<CommunityProjectFile> files;

    // Exact CommunityIndex identity used by the download resolver.
    std::wstring author_id;
    std::wstring channel;
    std::wstring release_tag;
    std::wstring asset_name;
    std::string asset_sha256;
    uint64_t asset_size = 0;
};

struct CommunitySubmission {
    std::wstring project_name;
    std::wstring version;
    CommunitySubmissionStatus status = CommunitySubmissionStatus::Draft;
    std::wstring updated;
    bool mock = true;
    std::wstring submitted_at;
    std::wstring review_note;
};

struct CommunitySubmissionDraft {
    std::wstring folder;
    std::wstring author;
    std::wstring project_name;
    std::wstring project_version;
    std::wstring game_version;
    std::wstring channel = L"stable";
    std::wstring project_id;
    std::wstring description;
    std::wstring changelog;
    std::vector<std::wstring> file_names;
    std::wstring scan_summary;
    std::wstring scan_error;
    bool scan_ok = false;
};

// Matches the publication workflow's safe package version directory segment.
std::wstring CommunityPackageVersionSegment(const std::wstring& value);

class CommunityPageModel {
public:
    CommunityPageModel();

    // Loads a signed single-file index; the caller supplies the already
    // verified/loaded community index. Mock cards are replaced only after the
    // signature verification succeeds.
    bool LoadSignedIndex(const std::wstring& index_path, const std::wstring& signature_path,
                         const std::string& public_key_hex, std::wstring* error = nullptr);
    void ApplyPublishedIndex(const CommunityIndex& index);
    // Only versions whose exact approved-packages ZIP path exists.
    void ApplyPublishedIndexFiltered(const CommunityIndex& index,
                                     const std::vector<std::wstring>& approved_package_paths);
    // Production app entry: remove every local sample and start from the
    // signed GitHub index only.
    void UseLiveIndexOnly();

    CommunitySection section() const { return section_; }
    void SetSection(CommunitySection section);

    CommunityPageStatus status() const { return status_; }
    // Test/screenshot hook only; not a production data source.
    void SetStatusForTesting(CommunityPageStatus status) {
        status_ = status;
        RebuildVisible();
    }

    CommunityDataSource data_source() const { return data_source_; }
    void SetDataSource(CommunityDataSource source) { data_source_ = source; }
    void SetDataSourceForTesting(CommunityDataSource source) { data_source_ = source; }
    const wchar_t* DataSourceLabel() const;

    CommunityStatusFilter status_filter() const { return status_filter_; }
    void SetStatusFilter(CommunityStatusFilter filter);

    const std::wstring& search() const { return search_; }
    void SetSearch(std::wstring value);

    const std::vector<CommunityProject>& projects() const { return projects_; }
    std::vector<size_t> VisibleProjectIndices() const;

    bool OpenProject(size_t project_index);
    void CloseDetail();
    bool detail_open() const { return detail_open_; }
    size_t detail_index() const { return detail_index_; }

    const std::vector<CommunitySubmission>& submissions() const { return submissions_; }

    void OpenSubmission();
    void CloseSubmission();
    CommunitySubmissionDraft& draft() { return draft_; }
    const CommunitySubmissionDraft& draft() const { return draft_; }

    void BeginRefresh();
    void FinishRefresh();
    bool refreshing() const { return status_ == CommunityPageStatus::Loading; }

    void SetScroll(float value) { scroll_ = value; }
    float scroll() const { return scroll_; }
    void SetScrollMax(float value) { scroll_max_ = value; }
    float scroll_max() const { return scroll_max_; }

    bool IsMockData() const { return data_source_ == CommunityDataSource::Mock; }
    std::wstring SourceLabel() const;
    std::wstring StatusMessage() const;

    static const wchar_t* SubmissionStatusLabel(CommunitySubmissionStatus status);

private:
    void RebuildVisible();

    CommunitySection section_ = CommunitySection::Browse;
    CommunityDataSource data_source_ = CommunityDataSource::Mock;
    CommunityStatusFilter status_filter_ = CommunityStatusFilter::All;
    CommunityPageStatus status_ = CommunityPageStatus::Normal;
    std::wstring search_;
    std::vector<CommunityProject> projects_;
    std::vector<CommunitySubmission> submissions_;
    CommunitySubmissionDraft draft_;
    std::vector<size_t> visible_;
    bool detail_open_ = false;
    size_t detail_index_ = 0;
    float scroll_ = 0.0f;
    float scroll_max_ = 0.0f;
};

}  // namespace wtu
