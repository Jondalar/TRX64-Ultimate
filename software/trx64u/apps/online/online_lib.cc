// The online search as a library linked into trx64u's app (T239.3 D12, P3-1, L-3, D58; U21): it registers the operations and state values of the search form and its results (app.toml
// puts the tabs "online" and "results" into F3), and exports the table "online" (online_api.h) that the file manager reads the folder "/Online" through. The search itself is online_search.cc;
// its client is online_http.cc and online_json.cc over api->net (the outgoing half of base 3.3: connect, resolve). A core that wants the search links the library online (its TOML B, with its menu record app.toml).
#include "libapi.h"
#include "libfmt.h"
#include "online_impl.h"

static const LibExportDecl k_exports[] = { { ONLINE_API_NAME, ONLINE_API_MAJOR, &online_table, sizeof(OnlineApi) } };

// The library's entry: the TOML B's [[library]] online names it (`register`, with its menu record app.toml); the base calls it at the start (base 4.0,
// MultiCore T239.3 D58: the library is linked into the app).
extern "C" int online_register(const LibApi *api, LibRecord *out)
{
    if (api->abi_major != U2A_ABI_MAJOR || !api->mem || !api->net || !api->job) {
        return 1;                                                    // the outgoing sockets and the jobs (every request runs on a job)
    }
    if (api->net->size < __builtin_offsetof(SvcNet, resolve) + sizeof(api->net->resolve)) {
        return 1;
    }
    online_attach(api);
    out->ops = online_ops;
    out->nops = online_nops;
    out->states = online_states;
    out->nstates = online_nstates;
    out->export_list = k_exports;
    out->nexport_list = 1;
    return 0;
}
