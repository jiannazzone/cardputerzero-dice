/* The one translation unit that compiles miniaudio (third_party/miniaudio, public domain / MIT-0).
   Only the low-level device API is used: sounds are synthesized and mixed in audio.cpp. */
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#include "miniaudio.h"
