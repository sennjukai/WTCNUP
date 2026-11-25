#include "community_page.h"

#include <iostream>

namespace {

int failures = 0;

void Check(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    } else {
        std::cout << "PASS " << name << "\n";
    }
}

}  // namespace

int main() {
    wtu::CommunityPageModel model;
    Check(model.IsMockData(), "mock source is explicit");
    Check(std::wstring(model.DataSourceLabel()) == L"Mock", "data source label is Mock");
    Check(model.projects().size() == 5, "mock project count");
    Check(model.VisibleProjectIndices().size() == 5, "browse shows all mock projects");
    Check(model.SourceLabel().find(L"Mock") != std::wstring::npos, "source label contains Mock");
    Check(!model.projects()[0].summary.empty(), "project summary exists");
    Check(model.projects()[0].supported_types.size() == 2, "supported file types exist");

    model.SetStatusFilter(wtu::CommunityStatusFilter::Available);
    Check(model.VisibleProjectIndices().size() == 3, "status filter available");
    model.SetStatusFilter(wtu::CommunityStatusFilter::Maintenance);
    Check(model.VisibleProjectIndices().size() == 1, "status filter maintenance");
    model.SetStatusFilter(wtu::CommunityStatusFilter::Archived);
    Check(model.VisibleProjectIndices().size() == 1, "status filter archived");
    model.SetStatusFilter(wtu::CommunityStatusFilter::All);

    model.SetSearch(L"汉化01");
    Check(model.VisibleProjectIndices().size() == 1, "search filters by name");

    model.SetSearch(L"示例作者二");
    Check(model.VisibleProjectIndices().size() == 2, "search filters by author");

    model.SetSearch(L"不存在的项目");
    Check(model.VisibleProjectIndices().empty(), "empty search result");

    model.SetSearch(L"");
    Check(model.OpenProject(0), "open project detail");
    Check(model.detail_open(), "detail state retained");
    model.CloseDetail();
    Check(!model.detail_open(), "detail close");

    model.SetSection(wtu::CommunitySection::MySubmissions);
    Check(model.section() == wtu::CommunitySection::MySubmissions, "my submissions section");
    Check(model.submissions().size() == 7, "all mock submission states present");
    Check(model.submissions()[4].status == wtu::CommunitySubmissionStatus::Approved, "approved distinct");
    Check(model.submissions()[5].status == wtu::CommunitySubmissionStatus::Published, "published distinct");
    Check(!model.submissions()[4].review_note.empty(), "review note exists");
    Check(!model.submissions()[4].submitted_at.empty(), "submission time exists");
    Check(std::wstring(wtu::CommunityPageModel::SubmissionStatusLabel(
              wtu::CommunitySubmissionStatus::Approved)) !=
              std::wstring(wtu::CommunityPageModel::SubmissionStatusLabel(
                  wtu::CommunitySubmissionStatus::Published)),
          "approved and published labels differ");

    model.SetStatusForTesting(wtu::CommunityPageStatus::Error);
    Check(model.VisibleProjectIndices().empty(), "error state has no synthetic rows");
    model.SetStatusForTesting(wtu::CommunityPageStatus::Offline);
    Check(model.VisibleProjectIndices().empty(), "offline state has no synthetic rows");

    model.SetStatusForTesting(wtu::CommunityPageStatus::Normal);
    model.SetScroll(42.0f);
    Check(model.scroll() == 42.0f, "scroll state retained");

    model.OpenSubmission();
    Check(model.section() == wtu::CommunitySection::Submit, "submission section");
    model.draft().author = L"示例作者";
    Check(model.draft().author == L"示例作者", "submission draft field");
    model.CloseSubmission();
    Check(model.section() == wtu::CommunitySection::MySubmissions, "submission back to my submissions");

    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "PASS community page model\n";
    return 0;
}
