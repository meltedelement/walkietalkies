#pragma once
#include <stdio.h>
#define ESP_LOGE(tag, ...) ((void)(tag), fprintf(stderr, __VA_ARGS__))
