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

using System;
using System.Collections.Concurrent;
using System.Reflection;
using System.Runtime.CompilerServices;
using ZLua.Marshaling;
using ZLua.Utils;

namespace ZLua.Emit
{
    /// <summary>
    /// C# optional/default parameter support for Mono Lua→C# invoke (spec 04-METHOD-OVERLOAD §3.3).
    /// Defaults are cached at bind/compile time; call path only reads the cache.
    /// </summary>
    internal static class DefaultParameterUtil
    {
        private sealed class ArityRegistryCache
        {
            public readonly ConcurrentDictionary<MethodBase, bool> HasOptionalDefaults =
                new ConcurrentDictionary<MethodBase, bool>();
            public readonly ConcurrentDictionary<MethodBase, int> MinLuaArity =
                new ConcurrentDictionary<MethodBase, int>();
        }

        private static readonly ConcurrentDictionary<MethodBase, object[]> s_cachedDefaults =
            new ConcurrentDictionary<MethodBase, object[]>();

        private static readonly ConditionalWeakTable<LuaMarshalAsXmlRegistry, ArityRegistryCache> s_arityByRegistry =
            new ConditionalWeakTable<LuaMarshalAsXmlRegistry, ArityRegistryCache>();

        private static readonly ArityRegistryCache s_noRegistryArity = new ArityRegistryCache();

        private static ArityRegistryCache GetArityCache()
        {
            LuaMarshalAsXmlRegistry registry = LuaMarshalAsXmlRegistry.Current;
            return registry != null ? s_arityByRegistry.GetOrCreateValue(registry) : s_noRegistryArity;
        }

        /// <summary>
        /// True when at least one trailing CLR parameter (after extension this) has a usable C# default.
        /// </summary>
        internal static bool HasOptionalDefaults(MethodBase method)
        {
            if (method == null)
            {
                return false;
            }

            return GetArityCache().HasOptionalDefaults.GetOrAdd(method, ComputeHasOptionalDefaults);
        }

        /// <summary>
        /// Minimum Lua stack slots when all trailing defaults are omitted.
        /// </summary>
        internal static int GetMinLuaArity(MethodBase method)
        {
            if (method == null)
            {
                return 0;
            }

            return GetArityCache().MinLuaArity.GetOrAdd(method, ComputeMinLuaArity);
        }

        /// <summary>
        /// Per CLR parameter: usable default value, or <see cref="Missing.Value"/> if not applicable.
        /// Built once per method.
        /// </summary>
        internal static object[] GetCachedDefaults(MethodBase method)
        {
            if (method == null)
            {
                return Array.Empty<object>();
            }

            return s_cachedDefaults.GetOrAdd(method, BuildCachedDefaults);
        }

        internal static bool TryGetDefaultValue(ParameterInfo parameter, out object value)
        {
            value = null;
            if (parameter == null)
            {
                return false;
            }

            if ((parameter.Attributes & ParameterAttributes.HasDefault) == 0)
            {
                return false;
            }

            try
            {
                value = parameter.DefaultValue;
            }
            catch (FormatException)
            {
                return false;
            }
            catch (InvalidOperationException)
            {
                return false;
            }

            if (value == DBNull.Value || value == Missing.Value)
            {
                value = null;
                return false;
            }

            return true;
        }

        private static bool ComputeHasOptionalDefaults(MethodBase method)
        {
            return GetMinLuaArity(method) < InterpretedMethodInvoker.GetLuaArity(method);
        }

        private static int ComputeMinLuaArity(MethodBase method)
        {
            ParameterInfo[] parameters = method.GetParameters();
            int paramStart = ExtensionMethodUtil.IsExtensionMethod(method) ? 1 : 0;
            int maxSlots = InterpretedMethodInvoker.GetLuaArity(method);
            int omitSlots = 0;
            for (int i = parameters.Length - 1; i >= paramStart; i--)
            {
                // params T[] may be omitted (empty array). Defaults before params remain omitable.
                if (!ParamsArrayUtil.IsParamsParameter(parameters[i])
                    && !TryGetDefaultValue(parameters[i], out _))
                {
                    break;
                }

                LuaMarshalBinding binding = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    parameters[i],
                    method,
                    LuaMarshalDirection.LuaToCSharp);
                omitSlots += binding.StackSlots;
            }

            int min = maxSlots - omitSlots;
            return min < 0 ? 0 : min;
        }

        private static object NormalizeDefaultValue(Type paramType, object value)
        {
            if (paramType.IsByRef)
            {
                paramType = paramType.GetElementType();
            }

            Type nullableUnderlying = Nullable.GetUnderlyingType(paramType);
            if (value == null)
            {
                if (paramType.IsValueType && nullableUnderlying == null)
                {
                    // The CLR metadata represents default(T) as null. Array elements are
                    // zero-initialized even when T declares a parameterless constructor.
                    return Array.CreateInstance(paramType, 1).GetValue(0);
                }

                return null;
            }

            Type targetType = nullableUnderlying ?? paramType;
            if (targetType.IsInstanceOfType(value))
            {
                return value;
            }

            if (targetType.IsEnum)
            {
                return Enum.ToObject(targetType, value);
            }

            if (value is IConvertible && (targetType.IsPrimitive || targetType == typeof(decimal)))
            {
                return Convert.ChangeType(value, targetType, System.Globalization.CultureInfo.InvariantCulture);
            }

            return value;
        }

        private static object[] BuildCachedDefaults(MethodBase method)
        {
            ParameterInfo[] parameters = method.GetParameters();
            var defaults = new object[parameters.Length];
            for (int i = 0; i < parameters.Length; i++)
            {
                if (TryGetDefaultValue(parameters[i], out object value))
                {
                    defaults[i] = NormalizeDefaultValue(parameters[i].ParameterType, value);
                }
                else
                {
                    defaults[i] = Missing.Value;
                }
            }

            return defaults;
        }
    }
}
