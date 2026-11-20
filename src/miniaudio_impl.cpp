// The only translation unit that holds miniaudio's implementation (third_party/miniaudio, public domain / MIT-0).
// Decoding, encoding and generation are not used: the engine hands the device finished PCM.
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
