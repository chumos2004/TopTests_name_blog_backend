#pragma once
#include "httplib.h"
#include "db.hpp"

void registerHandlers(httplib::Server& svr, Database& db);