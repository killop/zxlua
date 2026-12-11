// Copyright 2026 Code Philosophy
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices.ComTypes;
using dnlib.DotNet;
using ZLua.Meta;
using ZLua.Utils;

namespace ZLua.CppCodeGen
{
    public class DelegateBindingInfo
    {
        public TypeSig delegateType;

        public string uniqueName;
        public string stubName;

        public MethodDesc invokeMethod;

        public bool hasSharedNonDefaultMarshal;

        public string InvokeImplMethodName => $"InvokeImpl_{uniqueName}";
    }

    public class DelegateBridgeAnalyzer
    {
        public DelegateBridgeAnalyzer()
        {
        }


        private MethodDef FindInvokeMethod(TypeDef typeDef)
        {
            foreach (MethodDef methodDef in typeDef.Methods)
            {
                if (methodDef.Name == "Invoke")
                {
                    return methodDef;
                }
            }
            return null;
        }

        private DelegateBindingInfo Create(TypeSig type)
        {
            MethodDef invokeMethod = FindInvokeMethod(type.ToTypeDefOrRef().ResolveTypeDefThrow());
            GenericInstSig gis = type as GenericInstSig;
            List<TypeSig> klassInst = null;
            if (gis != null)
            {
                klassInst = gis.GenericArguments.ToList();
            }
            return new DelegateBindingInfo
            {
                delegateType = type,
                uniqueName = NameUtil.CreateUniqueName(invokeMethod, klassInst, null),
                stubName = NameUtil.CreateDelegateInvokeSignature(invokeMethod, klassInst, null),
                invokeMethod = MethodDesc.CreateMethodDesc(invokeMethod, klassInst, null, false),
            };
        }

        public List<DelegateBindingInfo> Collect(AssemblyCache assemblyCache, List<string> assemblyNames)
        {
            var results = new List<DelegateBindingInfo>();

            foreach (string assName in assemblyNames)
            {
                ModuleDefMD mod = assemblyCache.LoadModule(assName);
                foreach (TypeDef typeDef in mod.GetTypes())
                {
                    // Include non-public (nested) delegates so GetFunction<T> bridges are generated.
                    if (!MetaUtil.IsSubOfMulticastDelegate(typeDef.ToTypeSig()) || typeDef.HasGenericParameters)
                    {
                        continue;
                    }
                    results.Add(Create(typeDef.ToTypeSig()));
                }
                for (uint rid = 1, n = mod.Metadata.TablesStream.TypeSpecTable.Rows; rid <= n; rid++)
                {
                    TypeSpec ts = mod.ResolveTypeSpec(rid);
                    TypeSig sig = ts.TypeSig;
                    if (!MetaUtil.IsSubOfMulticastDelegate(sig) || sig.ContainsGenericParameter)
                    {
                        continue;
                    }
                    results.Add(Create(sig));
                }

            }
            return results;
        }
    }


    public class DelegateBridgeCodgen
    {
        private readonly AssemblyCache _assemblyCache;
        private readonly List<string> _assemblyNames;
        private readonly string _outputDir;

        public DelegateBridgeCodgen(AssemblyCache assemblyCache, List<string> assemblyNames, string outputDir)
        {
            _assemblyCache = assemblyCache;
            _assemblyNames = assemblyNames;
            _outputDir = outputDir;
        }

        public void Generate()
        {
            GenerateHeader();
            GenerateSource();
        }

        private void GenerateHeader()
        {
            var writer = new CodeWriter();
            writer.WriteLine("#pragma once");
            writer.WriteLine();
            writer.WriteLine("#include \"../bridge/BridgeDefs.h\"");
            writer.WriteLine();
            writer.WriteLine("namespace zlua");
            writer.WriteLine("{");
            writer.WriteLine("namespace delegatebridge");
            writer.WriteLine("{");
            writer.IncreaseIndent();
            writer.WriteLine($"extern const {ConstStrings.nameDelegateBridgeEntry} g_delegateBridges[];");
            writer.DecreaseIndent();
            writer.WriteLine("} // namespace delegatebridge");
            writer.WriteLine("} // namespace zlua");
            writer.Save(Path.Combine(_outputDir, "DelegateBridgeStub.h"));
        }

        private static bool HasAnyNonDefaultMarshalAs(DelegateBindingInfo binding)
        {
            if (binding == null || binding.invokeMethod == null)
            {
                return false;
            }
            if (!MetaUtil.IsVoid(binding.invokeMethod.ReturnInfo.type))
            {
                LuaMarshalAsInfo retMa = MarshalMetaUtil.GetLuaMarshalAsInfo(binding.invokeMethod.ReturnInfo.type, binding.invokeMethod.ReturnInfo.paramDef, ignoreMarshalAsFromParam: false);
                if (retMa != null && retMa.marshalType != LuaMarshalType.Default)
                {
                    return true;
                }
            }
            foreach (var p in binding.invokeMethod.ParamInfos)
            {
                LuaMarshalAsInfo pMa = MarshalMetaUtil.GetLuaMarshalAsInfo(p.type, p.paramDef, ignoreMarshalAsFromParam: false);
                if (pMa != null && pMa.marshalType != LuaMarshalType.Default)
                {
                    return true;
                }
            }
            return false;
        }

        private void GenerateSource()
        {
            var analyzer = new DelegateBridgeAnalyzer();
            List<DelegateBindingInfo> originalBindings = analyzer.Collect(_assemblyCache, _assemblyNames);
            var sortedBindings = originalBindings.Select(b => (b, $"{b.delegateType.FullName}"))
            .OrderBy(x => x.Item2).Select(x => x.Item1).ToList();

            var stubBindings = new Dictionary<string, DelegateBindingInfo>();
            var effectiveBindings = new List<DelegateBindingInfo>();
            foreach (var binding in sortedBindings)
            {
                bool nonDefault = HasAnyNonDefaultMarshalAs(binding);
                if (stubBindings.TryGetValue(binding.stubName, out var existing))
                {
                    if (nonDefault)
                    {
                        existing.hasSharedNonDefaultMarshal = true;
                    }
                    continue;
                }
                binding.hasSharedNonDefaultMarshal = nonDefault;
                binding.uniqueName = BridgeIdentity.Symbol("Delegate", binding.stubName);
                stubBindings.Add(binding.stubName, binding);
                effectiveBindings.Add(binding);
            }


            var writer = new CodeWriter();
            writer.WriteLine("#include \"DelegateBridgeStub.h\"");
            writer.WriteLine("#include <cstring>");
            writer.WriteLine();
            CodegenCommon.AddCommonIncludes(writer);
            writer.WriteLine("#include \"../bridge/DelegateBridge.h\"");
            writer.WriteLine("#include \"../utils/MetadataUtil.h\"");
            writer.WriteLine();
            writer.WriteLine("namespace zlua");
            writer.WriteLine("{");
            writer.WriteLine("namespace delegatebridge");
            writer.WriteLine("{");
            writer.IncreaseIndent();

            var forwardDeclareStructsGenerator = new ForwardDeclareStructsCodeGen();
            foreach (var binding in effectiveBindings)
            {
                forwardDeclareStructsGenerator.CollectStructDefs(binding.invokeMethod);
            }
            forwardDeclareStructsGenerator.WriteForwardDeclareStructs(writer);

            foreach (var binding in effectiveBindings)
            {
                GenerateDelegateBridgeFunction(writer, binding);
            }
            GenerateDelegateBridgeStub(writer, effectiveBindings);

            writer.DecreaseIndent();
            writer.WriteLine("} // namespace delegatebridge");
            writer.WriteLine("} // namespace zlua");
            writer.Save(Path.Combine(_outputDir, "DelegateBridgeStub.cpp"));
        }

        private static bool IsInlineVec3CandidateType(TypeSig typeSig, LuaMarshalAsInfo marshalAs)
        {
            if (typeSig == null || typeSig.RemovePinnedAndModifiers().IsByRef)
                return false;
            TypeSig bare = typeSig.RemovePinnedAndModifiers();
            if (bare == null || !bare.IsValueType)
                return false;
            if (marshalAs != null && marshalAs.marshalType != LuaMarshalType.Default)
                return false;
            TypeDef td = bare.ToTypeDefOrRef()?.ResolveTypeDef();
            if (td == null || td.IsEnum || td.HasGenericParameters || td.IsAutoLayout || td.IsExplicitLayout)
                return false;
            if (td.ClassLayout != null)
            {
                if (td.ClassLayout.ClassSize != 0 && td.ClassLayout.ClassSize != 12)
                    return false;
                if (td.ClassLayout.PackingSize != 0 && td.ClassLayout.PackingSize < 4)
                    return false;
            }
            string ns = td.Namespace?.String ?? string.Empty;
            string name = td.Name?.String ?? string.Empty;
            string asmName = td.Module?.Assembly?.Name?.String ?? string.Empty;
            bool isAllowed =
                (ns == "UnityEngine" && name == "Vector3" && (asmName == "UnityEngine.CoreModule" || asmName == "UnityEngine")) ||
                (ns == "System.Numerics" && name == "Vector3" && (asmName == "System.Numerics.Vectors" || asmName == "System.Numerics" || asmName == "mscorlib" || asmName == "System.Private.CoreLib" || asmName == "netstandard")) ||
                (ns == "Unity.Mathematics" && name == "float3" && asmName == "Unity.Mathematics");
            if (!isAllowed)
                return false;
            int floatCount = 0;
            foreach (FieldDef f in td.Fields)
            {
                if (f.IsStatic)
                    continue;
                if (!f.IsPublic || f.IsInitOnly || f.IsLiteral)
                    return false;
                TypeSig ft = f.FieldType?.RemovePinnedAndModifiers();
                if (ft == null || ft.ElementType != ElementType.R4)
                    return false;
                if (string.IsNullOrEmpty(f.Name) || f.Name.Length != 1)
                    return false;
                floatCount++;
            }
            return floatCount == 3;
        }

        private static int GetFastParamTag(string cppType)
        {
            switch (cppType)
            {
            case "int8_t":
            case "uint8_t":
            case "int16_t":
            case "uint16_t":
            case "int32_t":
            case "uint32_t":
            case "int64_t":
            case "Il2CppChar":
                return 1;
            case "float":
            case "double":
                return 2;
            case "bool":
                return 3;
            default:
                return 0;
            }
        }

        private static int GetFastRetTag(string cppType, bool isVoid)
        {
            if (isVoid) return 0;
            switch (cppType)
            {
            case "int32_t": return 1;
            case "int64_t": return 2;
            case "float":
            case "double": return 3;
            case "bool": return 4;
            case "uint32_t": return 5;
            default: return -1;
            }
        }

        private void GenerateDelegateBridgeFunction(CodeWriter writer, DelegateBindingInfo binding)
        {
            TypeSig returnType = binding.invokeMethod.ReturnInfo.type;
            string returnTypeName = NameUtil.GetTypeName(returnType);
            bool isVoidReturn = MetaUtil.IsVoid(returnType);
            string parameterNameAndTypesWithMethodInfo = string.Join(", ", new[] { "Il2CppObject* target" }
            .Concat(binding.invokeMethod.ParamInfos.Select(p => $"{NameUtil.GetTypeName(p.type)} {p.name}"))
            .Concat(new[] { $"{ConstStrings.typeMethodInfo} method" }));
            writer.WriteLine($"static {returnTypeName} {binding.InvokeImplMethodName}({parameterNameAndTypesWithMethodInfo})");
            writer.WriteLine("{");
            writer.IncreaseIndent();

            writer.WriteLine($"lua_State* L = LuaEnv::GetStateForInvoke(target);");
            bool canFastPrimPcall = !binding.hasSharedNonDefaultMarshal && binding.invokeMethod.ParamInfos.Count <= 4;
            bool usesInlineVec3 = false;
            LuaMarshalAsInfo retMarshalAsCheck = isVoidReturn
                ? null
                : MarshalMetaUtil.GetLuaMarshalAsInfo(binding.invokeMethod.ReturnInfo.type, binding.invokeMethod.ReturnInfo.paramDef, ignoreMarshalAsFromParam: false);
            int fastRetTag;
            if (isVoidReturn || CodegenCommon.CanEmitDirectDefaultPrimitiveMarshal(returnType, retMarshalAsCheck))
            {
                fastRetTag = GetFastRetTag(returnTypeName, isVoidReturn);
            }
            else if (IsInlineVec3CandidateType(returnType, retMarshalAsCheck))
            {
                fastRetTag = 6;
                usesInlineVec3 = true;
            }
            else
            {
                fastRetTag = -1;
            }
            if (fastRetTag < 0)
            {
                canFastPrimPcall = false;
            }

            var fastParamTags = new int[binding.invokeMethod.ParamInfos.Count];
            for (int pi = 0; pi < binding.invokeMethod.ParamInfos.Count; pi++)
            {
                var p = binding.invokeMethod.ParamInfos[pi];
                LuaMarshalAsInfo pMa = MarshalMetaUtil.GetLuaMarshalAsInfo(p.type, p.paramDef, ignoreMarshalAsFromParam: false);
                if (CodegenCommon.CanEmitDirectDefaultPrimitiveMarshal(p.type, pMa) && GetFastParamTag(NameUtil.GetTypeName(p.type)) != 0)
                {
                    fastParamTags[pi] = GetFastParamTag(NameUtil.GetTypeName(p.type));
                }
                else if (IsInlineVec3CandidateType(p.type, pMa))
                {
                    fastParamTags[pi] = 4;
                    usesInlineVec3 = true;
                }
                else
                {
                    canFastPrimPcall = false;
                }
            }

            writer.WriteLine("LuaMethod* luaMethod = reinterpret_cast<LuaMethod*>(target);");
            writer.WriteLine("(void)method;");

            MethodDef invokeDef = binding.invokeMethod.MethodDef;
            if (canFastPrimPcall)
            {
                int pc = binding.invokeMethod.ParamInfos.Count;
                writer.WriteLine(usesInlineVec3
                    ? "#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3) && ZLUA_VM_INLINE_VEC"
                    : "#if defined(ZLUA_FASTMT_V3)");
                writer.WriteLine("if (ZLUA_LIKELY(luaMethod->methodMarshalCtx->allDefaultMarshal))");
                writer.WriteLine("{");
                writer.IncreaseIndent();
                if (usesInlineVec3)
                {
                    var tagChecks = new List<string>();
                    for (int i = 0; i < pc; i++)
                    {
                        if (fastParamTags[i] == 4)
                        {
                            writer.WriteLine($"const int _vtag_p{i} = MarshalMeta::EnsureInlineVecTag(L, luaMethod->methodMarshalCtx->paramsMeta[{i}]);");
                            tagChecks.Add($"_vtag_p{i} > 0");
                        }
                    }
                    if (fastRetTag == 6)
                    {
                        writer.WriteLine("const int _vtag_ret = MarshalMeta::EnsureInlineVecTag(L, luaMethod->methodMarshalCtx->retMeta);");
                        tagChecks.Add("_vtag_ret > 0");
                    }
                    writer.WriteLine($"if (ZLUA_LIKELY({string.Join(" && ", tagChecks)}))");
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                }
                if (pc > 0)
                {
                    writer.WriteLine($"ZLuaFastVal _fargs[{pc}];");
                    for (int i = 0; i < pc; i++)
                    {
                        var p = binding.invokeMethod.ParamInfos[i];
                        int pTag = fastParamTags[i];
                        if (pTag == 1)
                            writer.WriteLine($"_fargs[{i}].tag = 1; _fargs[{i}].u.i = static_cast<lua_Integer>({p.name});");
                        else if (pTag == 2)
                            writer.WriteLine($"_fargs[{i}].tag = 2; _fargs[{i}].u.n = static_cast<lua_Number>({p.name});");
                        else if (pTag == 4)
                            writer.WriteLine($"_fargs[{i}].tag = 4; _fargs[{i}].u.v3.fullTt = _vtag_p{i}; std::memcpy(&_fargs[{i}].u.v3.x, &{p.name}, 12);");
                        else
                            writer.WriteLine($"_fargs[{i}].tag = 3; _fargs[{i}].u.b = ({p.name}) ? 1 : 0;");
                    }
                }
                writer.WriteLine("ZLuaFastVal _fret{};");
                if (fastRetTag == 6)
                {
                    writer.WriteLine("_fret.u.v3.fullTt = _vtag_ret;");
                }
                writer.WriteLine("const size_t _savedDepth = StructRegistry::GetCallDepth();");
                string argsArg = pc > 0 ? "_fargs" : "nullptr";
                writer.WriteLine($"const int _status = zlua_fast_pcall_prim(L, LuaEnv::g_errorHandlerRef, luaMethod->funcRef, {pc}, {argsArg}, {fastRetTag}, &_fret);");
                writer.WriteLine("StructRegistry::RestoreCallDepth(_savedDepth);");
                writer.WriteLine("if (ZLUA_LIKELY(_status == LUA_OK))");
                if (isVoidReturn)
                {
                    writer.WriteLine("    return;");
                }
                else if (fastRetTag == 1)
                {
                    writer.WriteLine("    return static_cast<int32_t>(_fret.u.i);");
                }
                else if (fastRetTag == 2)
                {
                    writer.WriteLine("    return static_cast<int64_t>(_fret.u.i);");
                }
                else if (fastRetTag == 3)
                {
                    writer.WriteLine($"    return static_cast<{returnTypeName}>(_fret.u.n);");
                }
                else if (fastRetTag == 4)
                {
                    writer.WriteLine("    return _fret.u.b != 0;");
                }
                else if (fastRetTag == 6)
                {
                    writer.WriteLine("{");
                    writer.WriteLine($"    {returnTypeName} _vret{{}};");
                    writer.WriteLine("    std::memcpy(&_vret, &_fret.u.v3.x, 12);");
                    writer.WriteLine("    return _vret;");
                    writer.WriteLine("}");
                }
                else
                {
                    writer.WriteLine("    return static_cast<uint32_t>(_fret.u.i);");
                }
                writer.WriteLine("if (_status > 0)");
                writer.WriteLine("    LuaUtil::ThrowPCallErrorAndPop(L, 2);");
                if (!isVoidReturn)
                {
                    writer.WriteLine("struct _Pop2Guard { lua_State* L; ~_Pop2Guard() { lua_pop(L, 2); } } _p2{ L };");
                    writer.WriteLine($"{returnTypeName} _retval{{}};");
                    writer.WriteLine("if (ZLUA_UNLIKELY((luaMethod->flags & 1u) != 0 && lua_isnil(L, -1)))");
                    writer.WriteLine("    return _retval;");
                    if (fastRetTag == 6)
                        writer.WriteLine("luaMethod->methodMarshalCtx->retMeta->lua2csWriter(L, -1, &_retval, false, luaMethod->methodMarshalCtx->retMeta);");
                    else
                        writer.WriteLine(CodegenCommon.GeneratePopStatement(invokeDef, "-1", "luaMethod->methodMarshalCtx->retMeta", "_retval", returnType, retMarshalAsCheck));
                    writer.WriteLine("return _retval;");
                }
                else
                {
                    writer.WriteLine("return;");
                }
                if (usesInlineVec3)
                {
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                }
                writer.DecreaseIndent();
                writer.WriteLine("}");
                writer.WriteLine("#endif");
            }

            // Unconditionally guard opaque handles on the general path (covers XML/type-level/shared OpaqueValue params).
            writer.WriteLine("OpaqueParameterScope opaqueScope;");
            writer.WriteLine("const MethodMarshalCtx* ctx = luaMethod->methodMarshalCtx;");
            writer.WriteLine($"LuaStackGuard guard(L);");
            int paramCount = binding.invokeMethod.ParamInfos.Count;
            writer.WriteLine($"int _totalPushSlots = {paramCount};");
            writer.WriteLine("if (ZLUA_UNLIKELY(!ctx->allDefaultMarshal))");
            writer.WriteLine("{");
            writer.IncreaseIndent();
            writer.WriteLine("_totalPushSlots = 0;");
            writer.WriteLine("for (uint8_t _pi = 0; _pi < ctx->method->parameters_count; ++_pi)");
            writer.WriteLine("{");
            writer.IncreaseIndent();
            writer.WriteLine("const MarshalMetaInfo* _pm = ctx->paramsMeta[_pi];");
            writer.WriteLine("_totalPushSlots += (_pm != nullptr && _pm->stackSlots > 1) ? _pm->stackSlots : 1;");
            writer.DecreaseIndent();
            writer.WriteLine("}");
            writer.DecreaseIndent();
            writer.WriteLine("}");
            writer.WriteLine("#if defined(ZLUA_FASTMT_V3)");
            writer.WriteLine("const int errfunc = zlua_fast_prepare_call(L, LuaEnv::g_errorHandlerRef, luaMethod->funcRef, _totalPushSlots + 4);");
            writer.WriteLine("if (ZLUA_UNLIKELY(errfunc <= 0)) LuaException::Throw(\"zlua: Lua stack overflow\");");
            writer.WriteLine("#else");
            writer.WriteLine("if (ZLUA_UNLIKELY(!lua_checkstack(L, _totalPushSlots + 6))) LuaException::Throw(\"zlua: Lua stack overflow\");");
            writer.WriteLine("const int errfunc = guard.GetTop() + 1;");
            writer.WriteLine("lua_rawgeti(L, LUA_REGISTRYINDEX, LuaEnv::g_errorHandlerRef);");
            writer.WriteLine("lua_rawgeti(L, LUA_REGISTRYINDEX, luaMethod->funcRef);");
            writer.WriteLine("#endif");
            writer.WriteLine("const int _funcTop = lua_gettop(L);");

            bool hasByRefParam = binding.invokeMethod.ParamInfos.Any(p => p.type.RemovePinnedAndModifiers().IsByRef);
            bool usedCtx = false;
            foreach (var param in binding.invokeMethod.ParamInfos)
            {
                LuaMarshalAsInfo marshalAs = MarshalMetaUtil.GetLuaMarshalAsInfo(param.type, param.paramDef, ignoreMarshalAsFromParam: false);
                string metaExpr = $"ctx->paramsMeta[{param.indexExcludedThis}]";
                if (param.type.RemovePinnedAndModifiers().IsByRef)
                {
                    usedCtx = true;
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine($"const MarshalMetaInfo* _pm = {metaExpr};");
                    writer.WriteLine("if (_pm->marshalType == LuaMarshalType::OpaqueValue)");
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine($"OpaqueValueMarshal::Push(L, &{param.name}, _pm->type);");
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                    writer.WriteLine($"else if (!MetadataUtil::IsOutParameter(ctx->method, {param.indexExcludedThis}))");
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine($"_pm->cs2luaWriter(L, {param.name}, _pm);");
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                }
                else if (!binding.hasSharedNonDefaultMarshal && CodegenCommon.CanEmitDirectDefaultPrimitiveMarshal(param.type, marshalAs))
                {
                    usedCtx = true;
                    writer.WriteLine("if (ZLUA_LIKELY(ctx->allDefaultMarshal))");
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine(CodegenCommon.GeneratePushStatement(invokeDef, metaExpr, param.name, param.type, marshalAs));
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                    writer.WriteLine("else");
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine($"{metaExpr}->cs2luaWriter(L, &{param.name}, {metaExpr});");
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                }
                else
                {
                    usedCtx = true;
                    writer.WriteLine(
                        $"{metaExpr}->cs2luaWriter(L, &{param.name}, {metaExpr});");
                }
            }

            writer.WriteLine("const int _nargs = lua_gettop(L) - _funcTop;");
            if (hasByRefParam)
            {
                if (isVoidReturn)
                {
                    writer.WriteLine("const int _retSlots = 0;");
                }
                else
                {
                    writer.WriteLine("const int _retSlots = (ctx->retMeta != nullptr && ctx->retMeta->stackSlots > 0) ? ctx->retMeta->stackSlots : 1;");
                }
                writer.WriteLine("int _totalRets = _retSlots;");
                writer.WriteLine("for (uint8_t _pi = 0; _pi < ctx->method->parameters_count; ++_pi)");
                writer.WriteLine("{");
                writer.IncreaseIndent();
                writer.WriteLine("const MarshalMetaInfo* _pm = ctx->paramsMeta[_pi];");
                writer.WriteLine("if (_pm->type->byref && _pm->marshalType != LuaMarshalType::OpaqueValue && MetadataUtil::IsByRefOutputParameter(ctx->method, _pi))");
                writer.WriteLine("    _totalRets += OutPushSlotCount(_pm);");
                writer.DecreaseIndent();
                writer.WriteLine("}");
                writer.WriteLine("if (ZLUA_UNLIKELY(_totalRets > 1 && !lua_checkstack(L, _totalRets + 2))) LuaException::Throw(\"zlua: Lua stack overflow\");");
                writer.WriteLine("LuaUtil::PCall(L, _nargs, _totalRets, errfunc);");
                writer.WriteLine("int _retCursor = lua_gettop(L) - _totalRets + 1;");
                if (!isVoidReturn)
                {
                    writer.WriteLine($"{returnTypeName} _retval{{}};");
                    writer.WriteLine("DelegateBridge::PopDelegateReturn(L, _retCursor, &_retval, ctx->retMeta, (luaMethod->flags & 1u) != 0);");
                    writer.WriteLine("_retCursor += _retSlots;");
                }
                foreach (var param in binding.invokeMethod.ParamInfos)
                {
                    if (!param.type.RemovePinnedAndModifiers().IsByRef)
                    {
                        continue;
                    }
                    string metaExpr = $"ctx->paramsMeta[{param.indexExcludedThis}]";
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine($"const MarshalMetaInfo* _pm = {metaExpr};");
                    writer.WriteLine($"if (_pm->marshalType != LuaMarshalType::OpaqueValue && MetadataUtil::IsByRefOutputParameter(ctx->method, {param.indexExcludedThis}))");
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine($"DelegateBridge::PopDelegateByRefOut(L, _retCursor, {param.name}, _pm);");
                    writer.WriteLine("_retCursor += OutPushSlotCount(_pm);");
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                }
                writer.WriteLine("(void)_retCursor;");
                if (!isVoidReturn)
                {
                    writer.WriteLine("return _retval;");
                }
            }
            else if (!isVoidReturn)
            {
                LuaMarshalAsInfo retMarshalAs =
                    MarshalMetaUtil.GetLuaMarshalAsInfo(binding.invokeMethod.ReturnInfo.type, binding.invokeMethod.ReturnInfo.paramDef, ignoreMarshalAsFromParam: false);
                bool canDirectRetPop = !binding.hasSharedNonDefaultMarshal && CodegenCommon.CanEmitDirectDefaultPrimitiveMarshal(returnType, retMarshalAs);
                if (canDirectRetPop)
                {
                    usedCtx = true;
                    writer.WriteLine("if (ZLUA_LIKELY(ctx->allDefaultMarshal))");
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine("LuaUtil::PCall(L, _nargs, 1, errfunc);");
                    string retvalName = "_retval";
                    writer.WriteLine($"{returnTypeName} {retvalName}{{}};");
                    writer.WriteLine($"if (ZLUA_UNLIKELY((luaMethod->flags & 1u) != 0 && lua_isnil(L, -1))) return {retvalName};");
                    writer.WriteLine(
                        CodegenCommon.GeneratePopStatement(invokeDef, "-1", "ctx->retMeta", retvalName, returnType, retMarshalAs));
                    writer.WriteLine($"return {retvalName};");
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                    writer.WriteLine("else");
                    writer.WriteLine("{");
                    writer.IncreaseIndent();
                    writer.WriteLine("const int _nrets = (ctx->retMeta != nullptr && ctx->retMeta->stackSlots > 0) ? ctx->retMeta->stackSlots : 1;");
                    writer.WriteLine("if (ZLUA_UNLIKELY(_nrets > 1 && !lua_checkstack(L, _nrets + 2))) LuaException::Throw(\"zlua: Lua stack overflow\");");
                    writer.WriteLine("LuaUtil::PCall(L, _nargs, _nrets, errfunc);");
                    writer.WriteLine($"{returnTypeName} {retvalName}{{}};");
                    writer.WriteLine($"if (ZLUA_UNLIKELY((luaMethod->flags & 1u) != 0 && _nrets == 1 && lua_isnil(L, -1))) return {retvalName};");
                    writer.WriteLine($"ctx->retMeta->lua2csWriter(L, -_nrets, &{retvalName}, false, ctx->retMeta);");
                    writer.WriteLine($"return {retvalName};");
                    writer.DecreaseIndent();
                    writer.WriteLine("}");
                }
                else
                {
                    usedCtx = true;
                    writer.WriteLine("const int _nrets = (ctx->retMeta != nullptr && ctx->retMeta->stackSlots > 0) ? ctx->retMeta->stackSlots : 1;");
                    writer.WriteLine("if (ZLUA_UNLIKELY(_nrets > 1 && !lua_checkstack(L, _nrets + 2))) LuaException::Throw(\"zlua: Lua stack overflow\");");
                    writer.WriteLine("LuaUtil::PCall(L, _nargs, _nrets, errfunc);");
                    string retvalName = "_retval";
                    writer.WriteLine($"{returnTypeName} {retvalName}{{}};");
                    writer.WriteLine($"if (ZLUA_UNLIKELY((luaMethod->flags & 1u) != 0 && _nrets == 1 && lua_isnil(L, -1))) return {retvalName};");
                    writer.WriteLine($"ctx->retMeta->lua2csWriter(L, -_nrets, &{retvalName}, false, ctx->retMeta);");
                    writer.WriteLine($"return {retvalName};");
                }
            }
            else
            {
                writer.WriteLine("LuaUtil::PCall(L, _nargs, 0, errfunc);");
                if (!usedCtx)
                {
                    writer.WriteLine("(void)ctx;");
                }
            }

            writer.DecreaseIndent();
            writer.WriteLine("}");
        }

        private void GenerateDelegateBridgeStub(CodeWriter writer, List<DelegateBindingInfo> bindings)
        {
            writer.WriteLine($"const {ConstStrings.nameDelegateBridgeEntry} g_delegateBridges[] = {{");
            writer.IncreaseIndent();
            foreach (var binding in bindings)
            {
                writer.WriteLine($"{{ {BridgeIdentity.CppLiteral(binding.stubName)}, ({ConstStrings.typeIl2CppMethodPointer}){binding.InvokeImplMethodName} }},");
            }
            writer.WriteLine($"{{ nullptr, nullptr }},");
            writer.DecreaseIndent();
            writer.WriteLine($"}};");
        }
    }
}