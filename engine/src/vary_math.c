#include "vary.h"
/* placeholder */
double cp_vary_random(uint64_t seed, size_t sample, size_t parameter) { (void)seed; (void)sample; (void)parameter; return 0.5; }
double cp_vary_normal_cdf(double z) { (void)z; return 0.5; }
double cp_vary_normal_quantile(double probability) { (void)probability; return 0.0; }
bool cp_vary_factor(const CpVaryPair *pairs, size_t pair_count, size_t count, CpVaryFactor *factor) { (void)pairs; (void)pair_count; (void)count; (void)factor; return false; }
bool cp_vary_sample(const CpVaryStudy *study, const CpVaryFactor *factor, size_t sample, CpQuantity values[CP_VARY_MAX_PARAMETERS]) { (void)study; (void)factor; (void)sample; (void)values; return false; }
