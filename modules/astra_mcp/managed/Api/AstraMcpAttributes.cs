using System;

namespace Astra.Mcp;

[AttributeUsage(AttributeTargets.Method, Inherited = false, AllowMultiple = false)]
public sealed class AstraToolAttribute : Attribute
{
    public string Name { get; }
    public string Description { get; set; } = "";
    public string Category { get; set; } = "game";
    public string[] Tags { get; set; } = Array.Empty<string>();
    public bool RequiresApproval { get; set; }
    public bool ThreadSafe { get; set; }
    public bool IsAsyncTask { get; set; }

    public AstraToolAttribute(string name, string description = "")
    {
        Name = name;
        Description = description ?? "";
    }
}

[AttributeUsage(AttributeTargets.Method, Inherited = false, AllowMultiple = false)]
public sealed class AstraResourceAttribute : Attribute
{
    public string Uri { get; }
    public string Name { get; set; } = "";
    public string Description { get; set; } = "";
    public string MimeType { get; set; } = "application/json";
    public int CacheTtlMs { get; set; }
    public bool ThreadSafe { get; set; }

    public AstraResourceAttribute(string uri, string name = "")
    {
        Uri = uri;
        Name = name ?? "";
    }
}

[AttributeUsage(AttributeTargets.Parameter | AttributeTargets.Property | AttributeTargets.Field, Inherited = false)]
public sealed class AstraParamAttribute : Attribute
{
    public string Description { get; }
    public bool Required { get; set; } = true;

    public AstraParamAttribute(string description)
    {
        Description = description ?? "";
    }
}
