#include "pages/coursePage.hpp"
#include "pages/curvesPage.hpp"
#include "pages/layersPage.hpp"
#include "pages/page.hpp"
#include "pages/rigPage.hpp"

namespace puppetworks {

std::vector<std::unique_ptr<Page>> makePages(PageContext& context) {
    std::vector<std::unique_ptr<Page>> pages;
    pages.push_back(std::make_unique<CoursePage>(context));
    pages.push_back(std::make_unique<LayersPage>(context));
    pages.push_back(std::make_unique<RigPage>(context));
    pages.push_back(std::make_unique<CurvesPage>(context));
    // A new page is one more line here, in the place its tab takes.
    return pages;
}

} // namespace puppetworks
