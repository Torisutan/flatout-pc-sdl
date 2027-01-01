// CMakeLists.txt has the switches for this file. Nothing of the C++ library may be used here: the linker could take it for the other files too
#ifdef __AVX2__
#define TRACE_NAME TraceWideAvx2
#include "WideTree.inl"
#endif
