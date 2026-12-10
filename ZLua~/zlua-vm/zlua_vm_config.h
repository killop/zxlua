/* ZLuaVM build configuration (overwritten by ZLua LocalInstaller from Settings). */
#ifndef zlua_vm_config_h
#define zlua_vm_config_h

#if !defined(ZLUA_VM_INLINE_VEC)
#define ZLUA_VM_INLINE_VEC 1
#endif

#if !defined(ZLUA_VM_NATIVE_JIT)
#define ZLUA_VM_NATIVE_JIT 1
#endif

/* Hard platform gate: never compile JIT codegen/W^X symbols on iOS, WebGL, or consoles. */
#if defined(__EMSCRIPTEN__) || defined(__SWITCH__) || defined(__ORBIS__) || defined(__PROSPERO__) || defined(_GAMING_XBOX)
#undef ZLUA_VM_NATIVE_JIT
#define ZLUA_VM_NATIVE_JIT 0
#elif defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#undef ZLUA_VM_NATIVE_JIT
#define ZLUA_VM_NATIVE_JIT 0
#endif
#endif

#endif
