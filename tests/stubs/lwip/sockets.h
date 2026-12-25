#pragma once
#include "idf.h"
#include <sys/select.h>   // select() / fd_set: web.cpp checks a client socket for room before a binary send
#include <sys/time.h>
