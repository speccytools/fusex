miniz 3.0.2, https://github.com/richgel999/miniz/tree/3.0.2
MIT license in LICENSE. Only the allocation-free low-level tinfl decoder is used.
miniz_export.h is the static-build export configuration.
Local patch: miniz_tinfl.c includes miniz_tinfl.h directly, avoiding unused compressor/archive APIs.
