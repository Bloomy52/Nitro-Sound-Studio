#pragma once

#include <iosfwd>

namespace ds_studio {

struct Catalog;
void write_catalog_json(std::ostream& output, const Catalog& catalog);

}
