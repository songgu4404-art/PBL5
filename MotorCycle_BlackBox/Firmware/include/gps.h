#pragma once
#include <cstdint>
int64_t gpsEpoch(const char *date, const char *time);
unsigned csvFields(char *line, char **fields, unsigned capacity);
