// Undo for deletes and edits. Before contacts are changed or deleted they are kept as they were, in this
// computer's config.db (so each computer undoes its own steps, also after a restart). The newest 50 steps are kept.
#pragma once
#include "database.h"

namespace undo {
// scope: "log" for the main log, or a contest log's name. label: what the step did, e.g. "delete 3 contacts".
void save(Db& store, LogDB& log, const Str& scope, const Str& label, const std::vector<long long>& ids, bool deleting);
void save_rows(Db& store, const Str& scope, const Str& label, const std::vector<Row>& rows, bool deleting);
Str last(Db& store, const Str& scope);   // what Undo would undo, "" if nothing
// Puts the contacts of the newest step back as they were and forgets the step. Returns its label ("" if none).
Str undo_last(Db& store, LogDB& log, const Str& scope, std::vector<long long>* ids = nullptr);
}
