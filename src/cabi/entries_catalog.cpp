#include <memory>
#include <utility>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/catalog_source.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/options_reader.hpp"
#include "cabi/statuses.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::HandOver;
using qvn::cabi::Statuses;

qvn_status qvn_catalog_create(qvn_catalog** out)
{
    if (!Arguments().all(out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary().run("catalog creation", [&]() -> qvn_status {
        HandOver().give(out, std::make_unique<qvn_catalog>(std::make_shared<const qvn::cabi::BuiltInCatalogSource>()));
        return QVN_STATUS_OK;
    });
}

void qvn_catalog_destroy(qvn_catalog* catalog)
{
    delete catalog;
}

qvn_status qvn_catalog_names(const qvn_catalog* catalog, qvn_strings** out)
{
    if (!Arguments().all(catalog, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary().run("catalog names", [&]() -> qvn_status {
        HandOver().give(out, std::make_unique<qvn_strings>(catalog->source->names()));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_catalog_holds(const qvn_catalog* catalog, const char* name, uint32_t* held)
{
    if (!Arguments().all(catalog, name, held)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *held = 0;
    return Boundary().run("catalog lookup", [&]() -> qvn_status {
        *held = catalog->source->holds(name) ? 1U : 0U;
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_catalog_open(const qvn_catalog* catalog, const qvn_options* options, qvn_session** out)
{
    if (!Arguments().all(catalog, options, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary().run("session opening", [&]() -> qvn_status {
        const auto request = qvn::cabi::OptionsReader().read(*options);
        if (!request) { return request.error(); }
        // A fault from here on reaches the caller's log.
        return Boundary(request->log.get()).run("session opening", [&]() -> qvn_status {
            auto opened = catalog->source->open(request->options);
            if (!opened) { return Statuses().of(opened.error()); }
            HandOver().give(out, std::make_unique<qvn_session>(std::move(*opened), request->log));
            return QVN_STATUS_OK;
        });
    });
}