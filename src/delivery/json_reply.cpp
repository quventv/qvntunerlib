#include "delivery/json_reply.hpp"

#include <format>
#include <utility>

#include "delivery/json_text.hpp"

namespace qvn::delivery {

void JsonReply::document(std::string body) const
{
    response_.set_content(std::move(body), content_type);
}

void JsonReply::refuse(int status, std::string_view code) const
{
    response_.status = status;
    document(std::format(R"({{"code":{}}})", JsonText().quoted(code)));
}

void JsonReply::uncached() const
{
    response_.set_header("Cache-Control", "no-store");
}

} // namespace qvn::delivery
