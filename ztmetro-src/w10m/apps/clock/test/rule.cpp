// Reads lines "RULE TIME OFFSET" and says the rules that give another offset. cities.py runs it.
#include <cstdio>
#include "../rule.hpp"
int main() { char r[99]; long long t; int o; while (scanf("%98s %lld %d", r, &t, &o) == 3) if (Rule::ahead(r, t) != o) puts(r); }
