// Uses the C++ interface of an installed package.
#include <iostream>

#include <qvntuner/catalog.hpp>
#include <qvntuner/qvntuner.hpp>
#include <qvntuner/server.hpp>

int main()
{
    const qvntuner::BackendCatalog catalog;
    qvntuner::Options options;
    options.backend = "no such backend";
    const auto refused = catalog.open(options);
    if (refused || refused.error() != qvntuner::Error::unknown_backend) {
        std::cerr << "A name the catalog does not hold was not refused as unknown.\n";
        return 1;
    }
    // Taking the address links the server.
    const auto start = &qvntuner::Server::start;
    if (start == nullptr) { return 1; }
    std::cout << "qvntuner " << qvntuner::version() << ", " << catalog.names().size() << " backends\n";
    return 0;
}