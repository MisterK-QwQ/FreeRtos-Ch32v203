namespace {

using InitFunction = void (*)();

void RunInitArray (InitFunction const *first, InitFunction const *last) {
    for (; first != last; ++first) {
        (*first)();
    }
}

}  // namespace

extern "C" {

// Provided by Ld/Link.ld. The WCH reset entry runs without the CRT start files.
extern InitFunction const __preinit_array_start[];
extern InitFunction const __preinit_array_end[];
extern InitFunction const __init_array_start[];
extern InitFunction const __init_array_end[];

void RuntimeInit() {
    RunInitArray (__preinit_array_start, __preinit_array_end);
    RunInitArray (__init_array_start, __init_array_end);
}

}  // extern "C"
