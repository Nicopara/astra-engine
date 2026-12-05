using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Text.Json;
using System.Text.Json.Nodes;
using Godot;

namespace Astra.Mcp;

/// <summary>
/// Generates JSON Schemas and binds MCP JSON arguments to strongly typed C# methods and DTOs.
/// </summary>
public static class AstraMcpSchemaGenerator
{
    internal static readonly JsonSerializerOptions DtoJsonOptions = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        PropertyNameCaseInsensitive = true,
        IncludeFields = true,
    };

    public static JsonObject GenerateMethodInputSchema(MethodInfo method)
    {
        ParameterInfo[] parameters = method.GetParameters();
        if (parameters.Length == 1 && IsComplexDtoType(parameters[0].ParameterType))
            return GenerateTypeSchema(parameters[0].ParameterType);

        var props = new JsonObject();
        var required = new JsonArray();

        for (int i = 0; i < parameters.Length; i++)
        {
            ParameterInfo p = parameters[i];
            if (p.ParameterType == typeof(JsonObject))
                return AstraMcpToolDefinition.CreateEmptyObjectSchema();

            JsonObject pSchema = GenerateTypeSchema(p.ParameterType);
            var paramAttr = p.GetCustomAttribute<AstraParamAttribute>();
            if (paramAttr != null && !string.IsNullOrWhiteSpace(paramAttr.Description))
                pSchema["description"] = paramAttr.Description;

            string key = p.Name ?? ("arg" + i);
            props[key] = pSchema;

            bool isReq = paramAttr != null ? paramAttr.Required : !p.IsOptional;
            if (isReq && !p.IsOptional && Nullable.GetUnderlyingType(p.ParameterType) == null)
                required.Add(key);
        }

        var schema = new JsonObject
        {
            ["type"] = "object",
            ["properties"] = props,
        };
        if (required.Count > 0)
            schema["required"] = required;
        return schema;
    }

    public static JsonObject GenerateTypeSchema(Type type)
    {
        Type underlying = Nullable.GetUnderlyingType(type) ?? type;

        if (underlying == typeof(string))
            return new JsonObject { ["type"] = "string" };
        if (underlying == typeof(bool))
            return new JsonObject { ["type"] = "boolean" };
        if (underlying == typeof(int) || underlying == typeof(long) || underlying == typeof(uint) || underlying == typeof(ulong) || underlying == typeof(short) || underlying == typeof(byte))
            return new JsonObject { ["type"] = "integer" };
        if (underlying == typeof(float) || underlying == typeof(double) || underlying == typeof(decimal))
            return new JsonObject { ["type"] = "number" };

        if (underlying.IsEnum)
        {
            var values = new JsonArray();
            foreach (string name in Enum.GetNames(underlying))
                values.Add(name);
            return new JsonObject
            {
                ["type"] = "string",
                ["enum"] = values,
            };
        }

        if (underlying == typeof(Vector2))
        {
            return new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["x"] = new JsonObject { ["type"] = "number" },
                    ["y"] = new JsonObject { ["type"] = "number" },
                },
            };
        }

        if (underlying == typeof(Vector3))
        {
            return new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["x"] = new JsonObject { ["type"] = "number" },
                    ["y"] = new JsonObject { ["type"] = "number" },
                    ["z"] = new JsonObject { ["type"] = "number" },
                },
            };
        }

        if (underlying == typeof(Color))
        {
            return new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["r"] = new JsonObject { ["type"] = "number" },
                    ["g"] = new JsonObject { ["type"] = "number" },
                    ["b"] = new JsonObject { ["type"] = "number" },
                    ["a"] = new JsonObject { ["type"] = "number" },
                },
            };
        }

        if (underlying.IsArray)
        {
            return new JsonObject
            {
                ["type"] = "array",
                ["items"] = GenerateTypeSchema(underlying.GetElementType()!),
            };
        }

        if (underlying.IsGenericType && typeof(IEnumerable).IsAssignableFrom(underlying))
        {
            Type elem = underlying.GetGenericArguments()[0];
            return new JsonObject
            {
                ["type"] = "array",
                ["items"] = GenerateTypeSchema(elem),
            };
        }

        var props = new JsonObject();
        var required = new JsonArray();

        foreach (PropertyInfo prop in underlying.GetProperties(BindingFlags.Public | BindingFlags.Instance))
        {
            if (!prop.CanRead) continue;
            string jsonName = ToCamelCase(prop.Name);
            JsonObject fieldSchema = GenerateTypeSchema(prop.PropertyType);
            var attr = prop.GetCustomAttribute<AstraParamAttribute>();
            if (attr != null && !string.IsNullOrWhiteSpace(attr.Description))
                fieldSchema["description"] = attr.Description;
            props[jsonName] = fieldSchema;
            if (attr != null && attr.Required && Nullable.GetUnderlyingType(prop.PropertyType) == null)
                required.Add(jsonName);
        }

        foreach (FieldInfo field in underlying.GetFields(BindingFlags.Public | BindingFlags.Instance))
        {
            string jsonName = ToCamelCase(field.Name);
            JsonObject fieldSchema = GenerateTypeSchema(field.FieldType);
            var attr = field.GetCustomAttribute<AstraParamAttribute>();
            if (attr != null && !string.IsNullOrWhiteSpace(attr.Description))
                fieldSchema["description"] = attr.Description;
            props[jsonName] = fieldSchema;
            if (attr != null && attr.Required && Nullable.GetUnderlyingType(field.FieldType) == null)
                required.Add(jsonName);
        }

        var objSchema = new JsonObject
        {
            ["type"] = "object",
            ["properties"] = props,
        };
        if (required.Count > 0)
            objSchema["required"] = required;
        return objSchema;
    }

    public static object[] BindMethodParameters(MethodInfo method, JsonObject args)
    {
        args ??= new JsonObject();
        ParameterInfo[] parameters = method.GetParameters();
        if (parameters.Length == 0) return Array.Empty<object>();

        if (parameters.Length == 1 && parameters[0].ParameterType == typeof(JsonObject))
            return new object[] { args };

        if (parameters.Length == 1 && IsComplexDtoType(parameters[0].ParameterType))
            return new object[] { BindValue(args, parameters[0].ParameterType) };

        var bound = new object[parameters.Length];
        for (int i = 0; i < parameters.Length; i++)
        {
            ParameterInfo p = parameters[i];
            JsonNode raw = FindCaseInsensitiveProperty(args, p.Name);
            if (raw == null)
            {
                bound[i] = p.HasDefaultValue ? p.DefaultValue : GetDefaultValue(p.ParameterType);
            }
            else
            {
                bound[i] = BindValue(raw, p.ParameterType);
            }
        }
        return bound;
    }

    public static object BindValue(JsonNode node, Type targetType)
    {
        if (node == null) return GetDefaultValue(targetType);

        Type underlying = Nullable.GetUnderlyingType(targetType) ?? targetType;

        if (underlying == typeof(JsonNode)) return node;
        if (underlying == typeof(JsonObject)) return node as JsonObject ?? new JsonObject();
        if (underlying == typeof(JsonArray)) return node as JsonArray ?? new JsonArray();

        if (underlying == typeof(string))
            return node is JsonValue jvs && jvs.TryGetValue<string>(out string s) ? s : node.ToString();

        if (underlying == typeof(bool))
        {
            if (node is JsonValue jvb && jvb.TryGetValue<bool>(out bool b)) return b;
            return bool.TryParse(node.ToString(), out bool parsed) && parsed;
        }

        if (underlying == typeof(int))
        {
            if (node is JsonValue jvi && jvi.TryGetValue<int>(out int iv)) return iv;
            if (node is JsonValue jvd && jvd.TryGetValue<double>(out double dv)) return (int)dv;
            return int.TryParse(node.ToString(), out int p) ? p : 0;
        }

        if (underlying == typeof(long))
        {
            if (node is JsonValue jvl && jvl.TryGetValue<long>(out long lv)) return lv;
            return long.TryParse(node.ToString(), out long p) ? p : 0L;
        }

        if (underlying == typeof(float))
        {
            if (node is JsonValue jvf && jvf.TryGetValue<float>(out float fv)) return fv;
            if (node is JsonValue jvd && jvd.TryGetValue<double>(out double dv)) return (float)dv;
            return float.TryParse(node.ToString(), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out float p) ? p : 0f;
        }

        if (underlying == typeof(double))
        {
            if (node is JsonValue jvd && jvd.TryGetValue<double>(out double dv)) return dv;
            return double.TryParse(node.ToString(), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out double p) ? p : 0.0;
        }

        if (underlying.IsEnum)
        {
            if (node is JsonValue jve && jve.TryGetValue<int>(out int numVal))
                return Enum.ToObject(underlying, numVal);
            return Enum.Parse(underlying, node.ToString(), ignoreCase: true);
        }

        if (underlying == typeof(Vector2) && node is JsonObject v2Obj)
        {
            return new Vector2(ReadFloat(v2Obj, "x"), ReadFloat(v2Obj, "y"));
        }

        if (underlying == typeof(Vector3) && node is JsonObject v3Obj)
        {
            return new Vector3(ReadFloat(v3Obj, "x"), ReadFloat(v3Obj, "y"), ReadFloat(v3Obj, "z"));
        }

        if (underlying == typeof(Color) && node is JsonObject cObj)
        {
            return new Color(ReadFloat(cObj, "r"), ReadFloat(cObj, "g"), ReadFloat(cObj, "b"), cObj.ContainsKey("a") ? ReadFloat(cObj, "a", 1f) : 1f);
        }

        return JsonSerializer.Deserialize(node.ToJsonString(), underlying, DtoJsonOptions);
    }

    public static AstraMcpToolResult SerializeResult(object value)
    {
        if (value is AstraMcpToolResult rich)
            return rich;

        if (value == null)
            return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true });

        if (value is JsonNode node)
            return AstraMcpToolResult.Complete(node);

        Type t = value.GetType();
        if (t.IsPrimitive || value is string || value is decimal || t.IsEnum)
        {
            return AstraMcpToolResult.Complete(new JsonObject
            {
                ["ok"] = true,
                ["value"] = JsonSerializer.SerializeToNode(value, DtoJsonOptions),
            });
        }

        JsonNode serialized = JsonSerializer.SerializeToNode(value, DtoJsonOptions);
        if (serialized is JsonObject obj)
        {
            if (!obj.ContainsKey("ok"))
                obj["ok"] = true;
            return AstraMcpToolResult.Complete(obj);
        }

        return AstraMcpToolResult.Complete(new JsonObject
        {
            ["ok"] = true,
            ["value"] = serialized,
        });
    }

    private static bool IsComplexDtoType(Type type)
    {
        Type u = Nullable.GetUnderlyingType(type) ?? type;
        if (u.IsPrimitive || u.IsEnum || u == typeof(string) || u == typeof(decimal)) return false;
        if (u == typeof(JsonObject) || u == typeof(JsonArray) || u == typeof(JsonNode)) return false;
        if (u == typeof(Vector2) || u == typeof(Vector3) || u == typeof(Color)) return false;
        if (u.IsArray || typeof(IEnumerable).IsAssignableFrom(u)) return false;
        return u.IsClass || (u.IsValueType && !u.IsPrimitive);
    }

    private static JsonNode FindCaseInsensitiveProperty(JsonObject obj, string name)
    {
        if (obj == null || string.IsNullOrEmpty(name)) return null;
        if (obj.TryGetPropertyValue(name, out var exact)) return exact;
        foreach (var kv in obj)
        {
            if (string.Equals(kv.Key, name, StringComparison.OrdinalIgnoreCase))
                return kv.Value;
        }
        return null;
    }

    private static float ReadFloat(JsonObject o, string key, float fallback = 0f)
    {
        JsonNode n = FindCaseInsensitiveProperty(o, key);
        if (n == null) return fallback;
        if (n is JsonValue jv && jv.TryGetValue<float>(out float f)) return f;
        if (n is JsonValue jvd && jvd.TryGetValue<double>(out double d)) return (float)d;
        return fallback;
    }

    private static string ToCamelCase(string s)
    {
        if (string.IsNullOrEmpty(s) || char.IsLower(s[0])) return s;
        return char.ToLowerInvariant(s[0]) + s.Substring(1);
    }

    private static object GetDefaultValue(Type type) =>
        type.IsValueType ? Activator.CreateInstance(type) : null;
}
