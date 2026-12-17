#include "check.h"
#include "core/url.h"

using vault::core::display_domain;
using vault::core::is_openable_web_url;
using vault::core::has_real_host;
using vault::core::host_problem;
using vault::core::HostProblem;

int main() {
    // Typical URLs.
    CHECK(display_domain("https://mail.example.com") == "mail.example.com");
    CHECK(display_domain("http://example.org/") == "example.org");
    CHECK(display_domain("https://www.example.com/login?next=1#top") == "example.com");

    // Each part that gets removed.
    CHECK(display_domain("https://shop.example.com:8443") == "shop.example.com");      // port
    CHECK(display_domain("https://shop.example.com/a/b/c") == "shop.example.com");     // path
    CHECK(display_domain("https://shop.example.com?q=x") == "shop.example.com");       // query
    CHECK(display_domain("https://shop.example.com#part") == "shop.example.com");      // fragment
    CHECK(display_domain("HTTPS://WWW.Shop.EXAMPLE.com") == "shop.example.com");       // case

    // Credentials inside a URL are never shown.
    CHECK(display_domain("https://demo_user:synthetic-Pass1@host.example.net/x") == "host.example.net");
    CHECK(display_domain("ftp://demo@files.example.org:21") == "files.example.org");

    // No scheme, IP addresses, odd input.
    CHECK(display_domain("example.net") == "example.net");
    CHECK(display_domain("www.example.net/path") == "example.net");
    CHECK(display_domain("http://192.0.2.1") == "192.0.2.1");
    CHECK(display_domain("http://192.0.2.1:8080/admin") == "192.0.2.1");
    CHECK(display_domain("").empty());
    CHECK(display_domain("https://").empty());
    CHECK(display_domain("/just/a/path").empty());

    // "www." is only removed at the start.
    CHECK(display_domain("https://mywww.example.com") == "mywww.example.com");

    // Only real web addresses may be opened in the browser.
    CHECK(is_openable_web_url("https://mail.example.com"));
    CHECK(is_openable_web_url("http://example.org/login?next=1"));
    CHECK(is_openable_web_url("HTTPS://Example.com"));
    CHECK(!is_openable_web_url("example.com"));                     // no scheme
    CHECK(!is_openable_web_url("https://"));                        // no host
    CHECK(!is_openable_web_url("file:///C:/Windows/System32/cmd.exe"));
    CHECK(!is_openable_web_url("javascript:alert(1)"));
    CHECK(!is_openable_web_url("mailto:demo@example.com"));
    CHECK(!is_openable_web_url("ftp://files.example.org"));
    CHECK(!is_openable_web_url("C:\\Program Files\\app.exe"));
    CHECK(!is_openable_web_url("https://example.com/a b"));         // a space
    CHECK(!is_openable_web_url("https://example.com/\nx"));         // a control character
    CHECK(!is_openable_web_url(""));

    // Why a host is refused (the editor shows the matching message).
    const std::string part63(63, 'a');
    const std::string part64(64, 'a');
    CHECK(host_problem("https://" + part63 + ".com") == HostProblem::None);
    CHECK(host_problem("https://" + part64 + ".com") == HostProblem::PartTooLong);  // the internet's 63 limit
    CHECK(host_problem("https://mail." + part64 + ".gh") == HostProblem::PartTooLong);
    CHECK(host_problem("https://hello") == HostProblem::NoEnding);
    CHECK(host_problem("https://example..com") == HostProblem::EmptyPart);
    CHECK(host_problem("https://example.") == HostProblem::EmptyPart);
    CHECK(host_problem("https://ex_ample.com") == HostProblem::BadCharacter);
    CHECK(host_problem("https://-example.com") == HostProblem::DashAtEdge);
    CHECK(host_problem("https://example.c") == HostProblem::BadEnding);
    CHECK(host_problem("https://example.123") == HostProblem::BadEnding);
    CHECK(host_problem("https://192.168.1.1") == HostProblem::None);
    CHECK(host_problem("https://localhost") == HostProblem::None);
    CHECK(has_real_host("https://" + part63 + ".com"));
    CHECK(!has_real_host("https://" + part64 + ".com"));

    return vault::test::result();
}
