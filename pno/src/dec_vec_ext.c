/* Keep new scalar/FMA emitters out of the established vector call graph,
 * preserving its compiler layout as coverage grows. */
#include "dec_vec_shared.h"
#define PNO_VEC_EXT_IMPL 1
#include "vec_emitters.def"
