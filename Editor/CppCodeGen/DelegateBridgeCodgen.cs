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
            writer.WriteLine();
            CodegenCommon.AddCommonIncludes(writer);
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
            LuaMarshalAsInfo retMarshalAsCheck = isVoidReturn
                ? null
                : MarshalMetaUtil.GetLuaMarshalAsInfo(binding.invokeMethod.ReturnInfo.paramDef, ignoreMarshalAsFromParam: false);
            int fastRetTag = (isVoidReturn || CodegenCommon.CanEmitDirectDefaultPrimitiveMarshal(returnType, retMarshalAsCheck))
                ? GetFastRetTag(returnTypeName, isVoidReturn)
                : -1;
            if (fastRetTag < 0)
            {
                canFastPrimPcall = false;
            }

            foreach (var p in binding.invokeMethod.ParamInfos)
            {
                LuaMarshalAsInfo pMa = MarshalMetaUtil.GetLuaMarshalAsInfo(p.type, p.paramDef, ignoreMarshalAsFromParam: false);
                if (!CodegenCommon.CanEmitDirectDefaultPrimitiveMarshal(p.type, pMa) || GetFastParamTag(NameUtil.GetTypeName(p.type)) == 0)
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
                writer.WriteLine("#if defined(ZLUA_FASTMT_V3)");
                writer.WriteLine("{");
                writer.IncreaseIndent();
                if (pc > 0)
                {
                    writer.WriteLine($"ZLuaFastVal _fargs[{pc}];");
                    for (int i = 0; i < pc; i++)
                    {
                        var p = binding.invokeMethod.ParamInfos[i];
                        string pType = NameUtil.GetTypeName(p.type);
                        int pTag = GetFastParamTag(pType);
                        if (pTag == 1)
                            writer.WriteLine($"_fargs[{i}].tag = 1; _fargs[{i}].u.i = static_cast<lua_Integer>({p.name});");
                        else if (pTag == 2)
                            writer.WriteLine($"_fargs[{i}].tag = 2; _fargs[{i}].u.n = static_cast<lua_Number>({p.name});");
                        else
                            writer.WriteLine($"_fargs[{i}].tag = 3; _fargs[{i}].u.b = ({p.name}) ? 1 : 0;");
                    }
                }
                writer.WriteLine("ZLuaFastVal _fret{};");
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
                    writer.WriteLine(CodegenCommon.GeneratePopStatement(invokeDef, "-1", "luaMethod->methodMarshalCtx->retMeta", "_retval", returnType, retMarshalAsCheck));
                    writer.WriteLine("return _retval;");
                }
                else
                {
                    writer.WriteLine("return;");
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
            writer.WriteLine("#if defined(ZLUA_FASTMT_V3)");
            writer.WriteLine($"const int errfunc = zlua_fast_prepare_call(L, LuaEnv::g_errorHandlerRef, luaMethod->funcRef, {paramCount});");
            writer.WriteLine("if (ZLUA_UNLIKELY(errfunc <= 0)) LuaException::Throw(\"zlua: Lua stack overflow\");");
            writer.WriteLine("#else");
            writer.WriteLine($"if (ZLUA_UNLIKELY(!lua_checkstack(L, {paramCount + 4}))) LuaException::Throw(\"zlua: Lua stack overflow\");");
            writer.WriteLine("const int errfunc = guard.GetTop() + 1;");
            writer.WriteLine("lua_rawgeti(L, LUA_REGISTRYINDEX, LuaEnv::g_errorHandlerRef);");
            writer.WriteLine("lua_rawgeti(L, LUA_REGISTRYINDEX, luaMethod->funcRef);");
            writer.WriteLine("#endif");
            writer.WriteLine("const int _funcTop = lua_gettop(L);");

            bool usedCtx = false;
            foreach (var param in binding.invokeMethod.ParamInfos)
            {
                LuaMarshalAsInfo marshalAs = MarshalMetaUtil.GetLuaMarshalAsInfo(param.type, param.paramDef, ignoreMarshalAsFromParam: false);
                string metaExpr = $"ctx->paramsMeta[{param.indexExcludedThis}]";
                if (param.type.IsByRef)
                {
                    // All C#->Lua delegate byref params (ref/in/out) pass caller pointer slot via OpaqueValue handle.
                    usedCtx = true;
                    writer.WriteLine($"OpaqueValueMarshal::Push(L, &{param.name}, {metaExpr}->type);");
                }
                else if (!binding.hasSharedNonDefaultMarshal && CodegenCommon.CanEmitDirectDefaultPrimitiveMarshal(param.type, marshalAs))
                {
                    writer.WriteLine(CodegenCommon.GeneratePushStatement(invokeDef, metaExpr, param.name, param.type, marshalAs));
                }
                else
                {
                    usedCtx = true;
                    writer.WriteLine(
                        $"{metaExpr}->cs2luaWriter(L, &{param.name}, {metaExpr});");
                }
            }

            writer.WriteLine("const int _nargs = lua_gettop(L) - _funcTop;");
            if (!isVoidReturn)
            {
                LuaMarshalAsInfo retMarshalAs =
                    MarshalMetaUtil.GetLuaMarshalAsInfo(binding.invokeMethod.ReturnInfo.type, binding.invokeMethod.ReturnInfo.paramDef, ignoreMarshalAsFromParam: false);
                bool canDirectRetPop = !binding.hasSharedNonDefaultMarshal && CodegenCommon.CanEmitDirectDefaultPrimitiveMarshal(returnType, retMarshalAs);
                if (canDirectRetPop)
                {
                    writer.WriteLine("LuaUtil::PCall(L, _nargs, 1, errfunc);");
                    string retvalName = "_retval";
                    writer.WriteLine($"{returnTypeName} {retvalName}{{}};");
                    writer.WriteLine(
                        CodegenCommon.GeneratePopStatement(invokeDef, "-1", "ctx->retMeta", retvalName, returnType, retMarshalAs));
                    if (!usedCtx)
                    {
                        writer.WriteLine("(void)ctx;");
                    }
                    writer.WriteLine($"return {retvalName};");
                }
                else
                {
                    usedCtx = true;
                    writer.WriteLine("const int _nrets = (ctx->retMeta != nullptr && ctx->retMeta->stackSlots > 0) ? ctx->retMeta->stackSlots : 1;");
                    writer.WriteLine("LuaUtil::PCall(L, _nargs, _nrets, errfunc);");
                    string retvalName = "_retval";
                    writer.WriteLine($"{returnTypeName} {retvalName}{{}};");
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