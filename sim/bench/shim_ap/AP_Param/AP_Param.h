// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of ArduPilot's EKF3.
#pragma once
// Parameters are plain values here. Defaults come from ArduPilot's own tables, see setup_object_defaults().
#include <AP_HAL/AP_HAL.h>
#include <stddef.h>
#include <stdint.h>
enum ap_var_type { AP_PARAM_NONE, AP_PARAM_INT8, AP_PARAM_INT16, AP_PARAM_INT32,
                   AP_PARAM_FLOAT, AP_PARAM_VECTOR3F, AP_PARAM_GROUP };
template <typename T, ap_var_type P> class AP_ParamT {
public:
    static constexpr ap_var_type vtype = P;
    const T &get() const { return _value; }
    void set(const T &v) { _value = v; }
    void set_and_save(const T &v) { _value = v; }
    void set_and_default(const T &v) { _value = v; }
    void save(bool = false) {}
    void set_enable(const T &v) { _value = v; }
    bool configured() const { return true; }
    operator const T &() const { return _value; }
protected:
    T _value;
};
template <typename E> class AP_Enum : public AP_ParamT<int8_t, AP_PARAM_INT8> {
public:
    operator E() const { return (E)_value; }
    E get() const { return (E)_value; }
    void set(E v) { _value = (int8_t)v; }
};
typedef AP_ParamT<int8_t, AP_PARAM_INT8> AP_Int8;
typedef AP_ParamT<int16_t, AP_PARAM_INT16> AP_Int16;
typedef AP_ParamT<int32_t, AP_PARAM_INT32> AP_Int32;
typedef AP_ParamT<float, AP_PARAM_FLOAT> AP_Float;
#define AP_PARAMDEFV(_t, _s, _pt) typedef AP_ParamT<_t, _pt> AP_##_s

class AP_Param {
public:
    struct GroupInfo { const char *name; ptrdiff_t offset; float def; ap_var_type type; };
    struct ConversionInfo { uint16_t a; uint32_t b; ap_var_type type; const char *name; };
    static void setup_object_defaults(void *o, const GroupInfo *g)
    {
        for (; g->name; g++) {
            char *p = (char *)o + g->offset;
            const float v = bench_ekf3_param(g->name, g->def);
            switch (g->type) {
            case AP_PARAM_INT8: *(int8_t *)p = (int8_t)v; break;
            case AP_PARAM_INT16: *(int16_t *)p = (int16_t)v; break;
            case AP_PARAM_INT32: *(int32_t *)p = (int32_t)v; break;
            case AP_PARAM_FLOAT: *(float *)p = v; break;
            default: break;
            }
        }
    }
    static bool find_top_level_key_by_pointer(const void *, uint16_t &) { return false; }
    static bool find_old_parameter(const ConversionInfo *, void *) { return false; }
    template <typename T> static bool set_and_save_by_name(const char *, T) { return false; }
};
#define AP_CLASSTYPE(clazz, element) (decltype(((clazz *)1)->element)::vtype)
#define AP_GROUPINFO_FLAGS(name, idx, clazz, element, def, flags) \
    {name, (ptrdiff_t)__builtin_offsetof(clazz, element), (float)(def), AP_CLASSTYPE(clazz, element)}
#define AP_GROUPINFO(name, idx, clazz, element, def) AP_GROUPINFO_FLAGS(name, idx, clazz, element, def, 0)
#define AP_SUBGROUPINFO(element, name, idx, thisclazz, elclazz) {name, 0, 0.0f, AP_PARAM_GROUP}
#define AP_SUBGROUPEXTENSION(name, idx, clazz, vinfo) {name, 0, 0.0f, AP_PARAM_GROUP}
#define AP_GROUPEND {nullptr, 0, 0.0f, AP_PARAM_NONE}
#define AP_PARAM_FLAG_ENABLE 1
