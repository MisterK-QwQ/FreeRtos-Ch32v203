#include "Module.hpp"

#include "Cfg.hpp"
#include "Utils/Fault.hpp"
#include "Utils/Serial.hpp"

namespace {

Module::Descriptor s_descriptors[Cfg::MaxModules] = {};
size_t s_count = 0;
bool s_overflow = false;
bool s_initialized = false;
bool s_started = false;

// 按 order 升序做稳定插入排序：order 相同时保持登记顺序
void Sort () {
    for (size_t i = 1; i < s_count; ++i) {
        const Module::Descriptor key = s_descriptors[i];
        size_t j = i;
        while (j > 0 && s_descriptors[j - 1].order > key.order) {
            s_descriptors[j] = s_descriptors[j - 1];
            --j;
        }
        s_descriptors[j] = key;
    }
}

}  // namespace

void Module::Register (const Descriptor &descriptor) {
    if (s_count >= Cfg::MaxModules) {
        s_overflow = true;  // 串口还没初始化，留到 InitAll() 再报
        return;
    }
    s_descriptors[s_count] = descriptor;
    ++s_count;
}

void Module::InitAll () {
    if (s_initialized) return;
    s_initialized = true;

    if (s_overflow) {
        Fault::Panic (Fault::Code::ModuleTableFull, __LINE__);
    }

    Sort ();
    for (size_t i = 0; i < s_count; ++i) {
        if (s_descriptors[i].init != nullptr) s_descriptors[i].init ();
    }
}

void Module::StartAll () {
    if (s_started) return;
    s_started = true;

    Sort ();
    for (size_t i = 0; i < s_count; ++i) {
        if (s_descriptors[i].start != nullptr) s_descriptors[i].start ();
    }
}

size_t Module::Count () {
    return s_count;
}

void Module::Report () {
    if constexpr (!Cfg::VerboseBoot) return;

    Serial::Str ("[module] ");
    Serial::Dec (static_cast<uint32_t> (s_count));
    Serial::Str (" module(s), capacity ");
    Serial::Dec (static_cast<uint32_t> (Cfg::MaxModules));
    Serial::Str ("\r\n");

    for (size_t i = 0; i < s_count; ++i) {
        const Descriptor &d = s_descriptors[i];
        Serial::Str ("  #");
        Serial::Dec (static_cast<uint32_t> (i));
        Serial::Str (" ");
        Serial::Str (d.name);
        Serial::Str (" order=");
        Serial::Dec (d.order);
        Serial::Str (" init=");
        Serial::Dec (d.init != nullptr ? 1u : 0u);
        Serial::Str (" task=");
        Serial::Str (d.taskName != nullptr ? d.taskName : "-");
        Serial::Str ("\r\n");
    }
}