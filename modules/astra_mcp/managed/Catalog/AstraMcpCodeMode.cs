using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using System.Text.Json.Nodes;

namespace Astra.Mcp;

/// <summary>
/// Code Mode 2.0 Engine for MCP 2026-07-28:
/// Compresses catalog into 4 meta-tools:
/// arch_search, arch_execute, arch_task_status, arch_save_snippet.
/// </summary>
public sealed class AstraMcpCodeMode
{
    private const int MaxTotalPipelineSteps = 128;

    private readonly AstraMcpToolRegistry _registry;
    private readonly AstraMcpTaskManager _tasks;

    public AstraMcpCodeMode(AstraMcpToolRegistry registry, AstraMcpTaskManager tasks)
    {
        _registry = registry;
        _tasks = tasks;
    }

    public void RegisterMetaTools()
    {
        var searchProps = new JsonObject
        {
            ["query"] = MakeProp("string", "Keyword to match against operation names, descriptions, categories, or tags (empty = list top operations)"),
            ["category"] = MakeProp("string", "Optional package/category filter"),
            ["includeSchemas"] = MakeProp("boolean", "If true, include full inputSchema and outputSchema for matched operations (default true)"),
            ["limit"] = MakeProp("integer", "Max matched operations to return (default 12, max 64)"),
        };
        _registry.RegisterMetaTool(new AstraMcpToolDefinition(
            "arch_search",
            "Code Mode 2.0 discovery: searches registered operations and saved snippets off the main thread with relevance scoring.",
            new JsonObject { ["type"] = "object", ["properties"] = searchProps },
            HandleSearch,
            category: "codemode",
            threadSafe: true
        ));

        var execProps = new JsonObject
        {
            ["snippetName"] = MakeProp("string", "Optional saved snippet name to execute instead of providing inline steps."),
            ["steps"] = MakeArrayProp("Ordered pipeline steps: kind='op'|'filter'|'project'|'aggregate'|'branch'|'foreach'|'wait_frames'."),
            ["returnVars"] = MakeArrayProp("Optional variable names to project into the compact final output."),
            ["dryRun"] = MakeProp("boolean", "If true, validates steps and approval requirements without mutating engine state."),
            ["approved"] = MakeProp("boolean", "Set true after user confirmation when a pipeline calls mutating operations."),
        };
        _registry.RegisterMetaTool(new AstraMcpToolDefinition(
            "arch_execute",
            "Code Mode 2.0 executor: runs chained pipelines (op, filter, project, aggregate, branch, foreach, wait_frames) with MRTR approval gating and async task promotion.",
            new JsonObject { ["type"] = "object", ["properties"] = execProps },
            HandleExecuteRich,
            category: "codemode"
        ));

        var taskProps = new JsonObject
        {
            ["action"] = MakeProp("string", "One of: get, list, cancel, update (default list)"),
            ["taskId"] = MakeProp("string", "Task ID returned by an async operation (required for get/cancel/update)"),
            ["input"] = new JsonObject { ["type"] = "object", ["description"] = "Input payload when action=update for an input_required task." },
        };
        _registry.RegisterMetaTool(new AstraMcpToolDefinition(
            "arch_task_status",
            "Polls, lists, updates (input_required), or cancels io.modelcontextprotocol/tasks runtime jobs.",
            new JsonObject { ["type"] = "object", ["properties"] = taskProps },
            HandleTaskStatus,
            category: "codemode",
            threadSafe: true
        ));

        var snipProps = new JsonObject
        {
            ["name"] = MakeProp("string", "Unique snippet identifier"),
            ["description"] = MakeProp("string", "Short description of what this workflow accomplishes"),
            ["steps"] = MakeArrayProp("Workflow steps array matching arch_execute format"),
            ["returnVars"] = MakeArrayProp("Optional default returnVars projection"),
            ["tags"] = MakeArrayProp("Optional discovery tags"),
        };
        _registry.RegisterMetaTool(new AstraMcpToolDefinition(
            "arch_save_snippet",
            "Persists a multi-step arch_execute workflow as a reusable snippet (also exposed via prompts/list and prompts/get).",
            new JsonObject { ["type"] = "object", ["properties"] = snipProps },
            HandleSaveSnippet,
            category: "codemode"
        ));
    }

    private JsonNode HandleSearch(JsonObject args)
    {
        string q = args["query"]?.GetValue<string>() ?? "";
        string cat = args["category"]?.GetValue<string>() ?? "";
        bool includeSchemas = args["includeSchemas"] == null || args["includeSchemas"].GetValue<bool>();
        int limit = args["limit"] != null ? args["limit"].GetValue<int>() : 12;
        return _registry.SearchCatalog(q, cat, includeSchemas, limit);
    }

    private JsonNode HandleTaskStatus(JsonObject args)
    {
        string action = (args["action"]?.GetValue<string>() ?? "list").ToLowerInvariant();
        string id = args["taskId"]?.GetValue<string>() ?? "";

        if (action == "get")
        {
            if (_tasks.TryGetTask(id, out var rec))
                return rec.ToJson(includeResult: true);
            return MakeError("Unknown taskId: " + id);
        }
        if (action == "update")
        {
            JsonObject input = args["input"] as JsonObject ?? new JsonObject();
            if (_tasks.UpdateTaskInput(id, input, out var rec, out string err))
                return rec.ToJson(includeResult: true);
            return MakeError(err ?? ("Unable to update taskId: " + id));
        }
        if (action == "cancel")
        {
            return new JsonObject
            {
                ["taskId"] = id,
                ["cancelled"] = _tasks.CancelTask(id),
            };
        }
        return _tasks.BuildTaskListJson();
    }

    private JsonNode HandleSaveSnippet(JsonObject args)
    {
        string name = args["name"]?.GetValue<string>() ?? "";
        var steps = args["steps"] as JsonArray;
        if (string.IsNullOrWhiteSpace(name) || steps == null || steps.Count == 0)
            return MakeError("Both 'name' and a non-empty 'steps' array are required.");

        var snip = new AstraMcpSavedSnippet
        {
            Name = name.Trim(),
            Description = args["description"]?.GetValue<string>() ?? "",
            Steps = steps.DeepClone() as JsonArray,
            ReturnVars = ExtractStringArray(args["returnVars"] as JsonArray),
            Tags = ExtractStringArray(args["tags"] as JsonArray),
        };
        _registry.SaveSnippet(snip);

        return new JsonObject
        {
            ["ok"] = true,
            ["name"] = snip.Name,
            ["stepCount"] = snip.Steps.Count,
            ["totalSnippets"] = _registry.SnippetCount,
        };
    }

    private AstraMcpToolResult HandleExecuteRich(JsonObject args)
    {
        JsonArray steps = args["steps"] as JsonArray;
        string[] returnVars = ExtractStringArray(args["returnVars"] as JsonArray);

        string snippetName = args["snippetName"]?.GetValue<string>() ?? "";
        if ((steps == null || steps.Count == 0) && !string.IsNullOrEmpty(snippetName))
        {
            if (!_registry.TryGetSnippet(snippetName, out var snip))
                return AstraMcpToolResult.Complete(MakeError("Unknown snippetName: " + snippetName));
            steps = snip.Steps;
            if (returnVars.Length == 0 && snip.ReturnVars != null)
                returnVars = snip.ReturnVars;
        }

        if (steps == null || steps.Count == 0)
            return AstraMcpToolResult.Complete(MakeError("Provide a non-empty 'steps' array or a valid 'snippetName'."));

        bool dryRun = args["dryRun"] != null && args["dryRun"].GetValue<bool>();
        bool approvalCarried = args["approved"] != null && args["approved"].GetValue<bool>();
        // Honour the flag only when this exact pipeline was gated first (see AstraMcpApprovalLedger).
        bool approved = approvalCarried && _registry.Approvals.Consume("arch_execute", steps);

        var pendingApprovals = new JsonArray();
        bool hasWaitFrames = false;
        if (!ValidateStepsRecursive(steps, approved, pendingApprovals, ref hasWaitFrames, out string validationError))
            return AstraMcpToolResult.Complete(MakeError(validationError));

        if (pendingApprovals.Count > 0)
        {
            _registry.Approvals.Request("arch_execute", steps);
            var approvalSchema = new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["approved"] = new JsonObject
                    {
                        ["type"] = "boolean",
                        ["const"] = true,
                        ["description"] = "Set to true to approve execution of all listed mutating operations.",
                    }
                },
                ["required"] = new JsonArray("approved"),
            };
            var context = new JsonObject
            {
                ["ok"] = false,
                ["needsApproval"] = true,
                ["pendingApprovals"] = pendingApprovals,
            };
            return AstraMcpToolResult.InputRequired(
                "Pipeline contains mutating operations requiring confirmation. Re-invoke arch_execute with approved=true.",
                approvalSchema,
                context);
        }

        if (dryRun)
        {
            return AstraMcpToolResult.Complete(new JsonObject
            {
                ["ok"] = true,
                ["dryRun"] = true,
                ["validatedSteps"] = steps.Count,
                ["asyncTaskRequired"] = hasWaitFrames,
            });
        }

        if (hasWaitFrames && _tasks != null)
        {
            var job = new CompositePipelineAsyncJob(this, steps.DeepClone() as JsonArray, returnVars);
            AstraMcpTaskRecord rec = _tasks.StartTask("arch_execute_pipeline", job);
            return AstraMcpToolResult.Task(rec);
        }

        var vars = new Dictionary<string, JsonNode>(StringComparer.Ordinal);
        int executedSteps = 0;
        JsonNode lastOutput = ExecuteStepBlock(steps, vars, ref executedSteps, out string singleAsyncTaskId, out string execErr);
        if (execErr != null)
            return AstraMcpToolResult.Complete(MakeError(execErr));

        if (steps.Count == 1 && !string.IsNullOrEmpty(singleAsyncTaskId) && _tasks != null && _tasks.TryGetTask(singleAsyncTaskId, out var taskRec))
            return AstraMcpToolResult.Task(taskRec);

        return AstraMcpToolResult.Complete(BuildFinalOutput(executedSteps, vars, returnVars, lastOutput));
    }

    private bool ValidateStepsRecursive(
        JsonArray steps,
        bool approved,
        JsonArray pendingApprovals,
        ref bool hasWaitFrames,
        out string error)
    {
        error = null;
        for (int i = 0; i < steps.Count; i++)
        {
            if (steps[i] is not JsonObject step)
            {
                error = $"Step {i} must be a JSON object.";
                return false;
            }

            string kind = (step["kind"]?.GetValue<string>() ?? "op").ToLowerInvariant();
            switch (kind)
            {
                case "op":
                {
                    string opName = step["op"]?.GetValue<string>() ?? "";
                    if (!_registry.TryGetOperation(opName, out var opDef))
                    {
                        error = $"Step {i} references unknown operation: {opName}";
                        return false;
                    }
                    if (opDef.RequiresApproval && !approved)
                    {
                        pendingApprovals.Add(new JsonObject
                        {
                            ["stepIndex"] = i,
                            ["op"] = opName,
                            ["description"] = opDef.Description,
                        });
                    }
                    break;
                }
                case "filter":
                case "project":
                case "aggregate":
                    break;
                case "wait_frames":
                    hasWaitFrames = true;
                    break;
                case "branch":
                {
                    if (step["then"] is JsonArray thenSteps && !ValidateStepsRecursive(thenSteps, approved, pendingApprovals, ref hasWaitFrames, out error))
                        return false;
                    if (step["else"] is JsonArray elseSteps && !ValidateStepsRecursive(elseSteps, approved, pendingApprovals, ref hasWaitFrames, out error))
                        return false;
                    break;
                }
                case "foreach":
                {
                    if (step["steps"] is not JsonArray body || body.Count == 0)
                    {
                        error = $"Step {i} foreach requires a non-empty 'steps' array.";
                        return false;
                    }
                    if (!ValidateStepsRecursive(body, approved, pendingApprovals, ref hasWaitFrames, out error))
                        return false;
                    break;
                }
                default:
                    error = $"Step {i} has an unsupported kind: {kind}";
                    return false;
            }
        }
        return true;
    }

    internal JsonNode ExecuteStepBlock(
        JsonArray steps,
        Dictionary<string, JsonNode> vars,
        ref int executedSteps,
        out string lastTaskId,
        out string error)
    {
        lastTaskId = null;
        error = null;
        JsonNode lastOutput = null;

        for (int i = 0; i < steps.Count; i++)
        {
            if (executedSteps >= MaxTotalPipelineSteps)
            {
                error = $"Pipeline exceeded safety limit of {MaxTotalPipelineSteps} executed steps.";
                return null;
            }

            var step = steps[i] as JsonObject;
            string kind = (step["kind"]?.GetValue<string>() ?? "op").ToLowerInvariant();
            string saveAs = step["saveAs"]?.GetValue<string>() ?? "";

            switch (kind)
            {
                case "filter":
                    lastOutput = ExecuteLocalFilterStep(step, vars);
                    break;
                case "project":
                    lastOutput = ExecuteLocalProjectStep(step, vars);
                    break;
                case "aggregate":
                    lastOutput = ExecuteLocalAggregateStep(step, vars);
                    break;
                case "branch":
                {
                    bool cond = EvaluateBranchCondition(step["if"] as JsonObject, vars);
                    JsonArray branchSteps = cond ? step["then"] as JsonArray : step["else"] as JsonArray;
                    if (branchSteps != null && branchSteps.Count > 0)
                    {
                        lastOutput = ExecuteStepBlock(branchSteps, vars, ref executedSteps, out string subTaskId, out error);
                        if (error != null) return null;
                        if (!string.IsNullOrEmpty(subTaskId)) lastTaskId = subTaskId;
                    }
                    break;
                }
                case "foreach":
                {
                    lastOutput = ExecuteForeachStep(step, vars, ref executedSteps, out error);
                    if (error != null) return null;
                    break;
                }
                case "op":
                {
                    string opName = step["op"]?.GetValue<string>() ?? "";
                    if (!_registry.TryGetOperation(opName, out var opDef))
                    {
                        error = $"Unknown operation at step {i}: {opName}";
                        return null;
                    }
                    JsonObject rawArgs = step["args"] as JsonObject ?? new JsonObject();
                    JsonObject resolvedArgs = ResolveTemplateNode(rawArgs, vars) as JsonObject ?? new JsonObject();
                    lastOutput = opDef.RichHandler != null
                        ? (opDef.RichHandler(resolvedArgs)?.Payload ?? new JsonObject())
                        : opDef.Handler(resolvedArgs);

                    if (opDef.IsAsyncTask && lastOutput is JsonObject lo && lo["taskId"] is JsonValue tid && tid.TryGetValue<string>(out string tidStr))
                        lastTaskId = tidStr;
                    break;
                }
            }

            if (!string.IsNullOrEmpty(saveAs) && lastOutput != null)
                vars[saveAs] = lastOutput.DeepClone();

            executedSteps++;
        }

        return lastOutput;
    }

    private JsonNode ExecuteForeachStep(
        JsonObject step,
        Dictionary<string, JsonNode> vars,
        ref int executedSteps,
        out string error)
    {
        error = null;
        string fromVar = step["fromVar"]?.GetValue<string>() ?? "";
        string arrayPath = step["arrayPath"]?.GetValue<string>() ?? "";
        int limit = Math.Clamp(step["limit"] != null ? step["limit"].GetValue<int>() : 32, 1, 64);

        if (!vars.TryGetValue(fromVar, out var srcNode) || srcNode == null)
        {
            error = "foreach source variable not found: " + fromVar;
            return null;
        }
        JsonNode targetArrNode = string.IsNullOrEmpty(arrayPath) ? srcNode : NavigatePath(srcNode, arrayPath);
        if (targetArrNode is not JsonArray arr)
        {
            error = $"foreach target is not a JSON array: {fromVar}.{arrayPath}";
            return null;
        }

        var body = step["steps"] as JsonArray;
        var results = new JsonArray();
        int count = Math.Min(arr.Count, limit);

        vars.TryGetValue("item", out var prevItem);
        vars.TryGetValue("index", out var prevIndex);

        for (int idx = 0; idx < count; idx++)
        {
            vars["item"] = arr[idx]?.DeepClone();
            vars["index"] = JsonValue.Create(idx);
            JsonNode iterOut = ExecuteStepBlock(body, vars, ref executedSteps, out _, out error);
            if (error != null) break;
            results.Add(iterOut?.DeepClone());
        }

        if (prevItem != null) vars["item"] = prevItem; else vars.Remove("item");
        if (prevIndex != null) vars["index"] = prevIndex; else vars.Remove("index");

        return new JsonObject
        {
            ["iteratedCount"] = results.Count,
            ["results"] = results,
        };
    }

    internal static JsonObject BuildFinalOutput(int executedSteps, Dictionary<string, JsonNode> vars, string[] returnVars, JsonNode lastOutput)
    {
        var result = new JsonObject
        {
            ["ok"] = true,
            ["executedSteps"] = executedSteps,
        };

        if (returnVars != null && returnVars.Length > 0)
        {
            var projected = new JsonObject();
            for (int i = 0; i < returnVars.Length; i++)
            {
                string k = returnVars[i];
                if (vars.TryGetValue(k, out var val))
                    projected[k] = val?.DeepClone();
            }
            result["vars"] = projected;
        }
        else if (lastOutput != null)
        {
            result["output"] = lastOutput.DeepClone();
        }
        return result;
    }

    private static JsonNode ExecuteLocalFilterStep(JsonObject step, Dictionary<string, JsonNode> vars)
    {
        string fromVar = step["fromVar"]?.GetValue<string>() ?? "";
        string arrayPath = step["arrayPath"]?.GetValue<string>() ?? "";
        string field = step["field"]?.GetValue<string>() ?? "";
        string cmp = (step["cmp"]?.GetValue<string>() ?? "==").ToLowerInvariant();
        JsonNode targetVal = step["value"];
        int maxReturn = Math.Clamp(step["limit"] != null ? step["limit"].GetValue<int>() : 64, 1, 256);

        if (!vars.TryGetValue(fromVar, out var srcNode) || srcNode == null)
            return MakeError("Filter source variable not found: " + fromVar);

        JsonNode targetArrNode = string.IsNullOrEmpty(arrayPath) ? srcNode : NavigatePath(srcNode, arrayPath);
        if (targetArrNode is not JsonArray arr)
            return MakeError("Filter target is not a JSON array: " + fromVar + "." + arrayPath);

        var filtered = new JsonArray();
        int totalMatched = 0;
        for (int i = 0; i < arr.Count; i++)
        {
            var elem = arr[i];
            JsonNode candidate = string.IsNullOrEmpty(field) ? elem : NavigatePath(elem, field);
            if (EvaluateComparison(candidate, cmp, targetVal))
            {
                totalMatched++;
                if (filtered.Count < maxReturn)
                    filtered.Add(elem?.DeepClone());
            }
        }

        return new JsonObject
        {
            ["sourceCount"] = arr.Count,
            ["matchedCount"] = totalMatched,
            ["items"] = filtered,
        };
    }

    private static JsonNode ExecuteLocalProjectStep(JsonObject step, Dictionary<string, JsonNode> vars)
    {
        string fromVar = step["fromVar"]?.GetValue<string>() ?? "";
        string arrayPath = step["arrayPath"]?.GetValue<string>() ?? "";
        var fields = ExtractStringArray(step["fields"] as JsonArray);
        if (!vars.TryGetValue(fromVar, out var srcNode) || srcNode == null)
            return MakeError("Project source variable not found: " + fromVar);

        JsonNode target = string.IsNullOrEmpty(arrayPath) ? srcNode : NavigatePath(srcNode, arrayPath);
        if (target is JsonArray arr)
        {
            var outArr = new JsonArray();
            for (int i = 0; i < arr.Count; i++)
                outArr.Add(ProjectObject(arr[i], fields));
            return new JsonObject { ["count"] = outArr.Count, ["items"] = outArr };
        }
        return ProjectObject(target, fields);
    }

    private static JsonObject ProjectObject(JsonNode node, string[] fields)
    {
        var projected = new JsonObject();
        if (node == null) return projected;
        for (int i = 0; i < fields.Length; i++)
        {
            string spec = fields[i];
            int colon = spec.IndexOf(':');
            string outKey = colon > 0 ? spec.Substring(0, colon).Trim() : spec;
            string srcPath = colon > 0 ? spec.Substring(colon + 1).Trim() : spec;
            projected[outKey] = NavigatePath(node, srcPath)?.DeepClone();
        }
        return projected;
    }

    private static JsonNode ExecuteLocalAggregateStep(JsonObject step, Dictionary<string, JsonNode> vars)
    {
        string fromVar = step["fromVar"]?.GetValue<string>() ?? "";
        string arrayPath = step["arrayPath"]?.GetValue<string>() ?? "";
        string field = step["field"]?.GetValue<string>() ?? "";
        string op = (step["op"]?.GetValue<string>() ?? "count").ToLowerInvariant();

        if (!vars.TryGetValue(fromVar, out var srcNode) || srcNode == null)
            return MakeError("Aggregate source variable not found: " + fromVar);

        JsonNode targetArrNode = string.IsNullOrEmpty(arrayPath) ? srcNode : NavigatePath(srcNode, arrayPath);
        if (targetArrNode is not JsonArray arr)
            return MakeError("Aggregate target is not a JSON array: " + fromVar + "." + arrayPath);

        if (op == "count")
            return new JsonObject { ["op"] = "count", ["value"] = arr.Count };

        if (op == "groupby" && !string.IsNullOrEmpty(field))
        {
            var counts = new Dictionary<string, int>(StringComparer.Ordinal);
            for (int i = 0; i < arr.Count; i++)
            {
                string key = NavigatePath(arr[i], field)?.ToString() ?? "<null>";
                counts.TryGetValue(key, out int c);
                counts[key] = c + 1;
            }
            var groupsObj = new JsonObject();
            foreach (var kv in counts) groupsObj[kv.Key] = kv.Value;
            return new JsonObject { ["op"] = "groupBy", ["groups"] = groupsObj, ["total"] = arr.Count };
        }

        double sum = 0, min = double.MaxValue, max = double.MinValue;
        int numericCount = 0;
        for (int i = 0; i < arr.Count; i++)
        {
            JsonNode cand = string.IsNullOrEmpty(field) ? arr[i] : NavigatePath(arr[i], field);
            if (TryGetDouble(cand, out double val))
            {
                sum += val;
                if (val < min) min = val;
                if (val > max) max = val;
                numericCount++;
            }
        }

        double computed = op switch
        {
            "sum" => sum,
            "min" => numericCount > 0 ? min : 0.0,
            "max" => numericCount > 0 ? max : 0.0,
            "avg" => numericCount > 0 ? sum / numericCount : 0.0,
            _ => numericCount,
        };

        return new JsonObject
        {
            ["op"] = op,
            ["count"] = numericCount,
            ["value"] = Math.Round(computed, 5),
        };
    }

    private static bool EvaluateBranchCondition(JsonObject cond, Dictionary<string, JsonNode> vars)
    {
        if (cond == null) return false;
        string fromVar = cond["fromVar"]?.GetValue<string>() ?? "";
        string path = cond["path"]?.GetValue<string>() ?? "";
        string cmp = (cond["cmp"]?.GetValue<string>() ?? "==").ToLowerInvariant();
        if (!vars.TryGetValue(fromVar, out var root)) return false;
        JsonNode candidate = string.IsNullOrEmpty(path) ? root : NavigatePath(root, path);
        return EvaluateComparison(candidate, cmp, cond["value"]);
    }

    private static bool EvaluateComparison(JsonNode left, string cmp, JsonNode right)
    {
        if (cmp == "exists") return left != null;
        if (left == null || right == null)
            return cmp == "==" ? (left == null && right == null) : (cmp == "!=" && (left != null || right != null));

        if (TryGetDouble(left, out double ld) && TryGetDouble(right, out double rd))
        {
            return cmp switch
            {
                "==" => Math.Abs(ld - rd) < 1e-6,
                "!=" => Math.Abs(ld - rd) >= 1e-6,
                ">" => ld > rd,
                ">=" => ld >= rd,
                "<" => ld < rd,
                "<=" => ld <= rd,
                _ => false,
            };
        }

        string ls = left.ToString();
        string rs = right.ToString();
        return cmp switch
        {
            "==" => string.Equals(ls, rs, StringComparison.OrdinalIgnoreCase),
            "!=" => !string.Equals(ls, rs, StringComparison.OrdinalIgnoreCase),
            "contains" => ls.IndexOf(rs, StringComparison.OrdinalIgnoreCase) >= 0,
            "startswith" => ls.StartsWith(rs, StringComparison.OrdinalIgnoreCase),
            _ => false,
        };
    }

    private static bool TryGetDouble(JsonNode node, out double val)
    {
        val = 0;
        if (node is JsonValue jv)
        {
            if (jv.TryGetValue<double>(out val)) return true;
            if (jv.TryGetValue<int>(out int iv)) { val = iv; return true; }
            if (jv.TryGetValue<float>(out float fv)) { val = fv; return true; }
            if (jv.TryGetValue<long>(out long lv)) { val = lv; return true; }
        }
        return false;
    }

    private static JsonNode ResolveTemplateNode(JsonNode node, Dictionary<string, JsonNode> vars)
    {
        if (node == null) return null;
        if (node is JsonValue jv && jv.TryGetValue<string>(out string s))
        {
            if (s.StartsWith("$vars.", StringComparison.Ordinal))
                return LookupVarExpr(s.Substring(6), vars)?.DeepClone();
            if (s.Contains("${vars.", StringComparison.Ordinal))
                return JsonValue.Create(InterpolateVars(s, vars));
        }
        if (node is JsonObject obj)
        {
            var copy = new JsonObject();
            foreach (var kv in obj)
                copy[kv.Key] = ResolveTemplateNode(kv.Value, vars);
            return copy;
        }
        if (node is JsonArray arr)
        {
            var copy = new JsonArray();
            for (int i = 0; i < arr.Count; i++)
                copy.Add(ResolveTemplateNode(arr[i], vars));
            return copy;
        }
        return node.DeepClone();
    }

    private static JsonNode LookupVarExpr(string expr, Dictionary<string, JsonNode> vars)
    {
        int dot = expr.IndexOf('.');
        string rootKey = dot >= 0 ? expr.Substring(0, dot) : expr;
        string subPath = dot >= 0 ? expr.Substring(dot + 1) : "";
        if (!vars.TryGetValue(rootKey, out var rootVal))
            return null;
        return string.IsNullOrEmpty(subPath) ? rootVal : NavigatePath(rootVal, subPath);
    }

    private static string InterpolateVars(string template, Dictionary<string, JsonNode> vars)
    {
        var sb = new StringBuilder(template.Length);
        int i = 0;
        while (i < template.Length)
        {
            int start = template.IndexOf("${vars.", i, StringComparison.Ordinal);
            if (start < 0)
            {
                sb.Append(template, i, template.Length - i);
                break;
            }
            sb.Append(template, i, start - i);
            int end = template.IndexOf('}', start + 7);
            if (end < 0)
            {
                sb.Append(template, start, template.Length - start);
                break;
            }
            string expr = template.Substring(start + 7, end - (start + 7));
            JsonNode resolved = LookupVarExpr(expr, vars);
            if (resolved != null)
                sb.Append(resolved is JsonValue jv && jv.TryGetValue<string>(out string raw) ? raw : resolved.ToJsonString());
            i = end + 1;
        }
        return sb.ToString();
    }

    private static JsonNode NavigatePath(JsonNode node, string path)
    {
        if (node == null || string.IsNullOrEmpty(path)) return node;
        string[] parts = path.Split('.');
        JsonNode cur = node;
        for (int i = 0; i < parts.Length; i++)
        {
            if (cur is JsonObject obj && obj.TryGetPropertyValue(parts[i], out var next))
                cur = next;
            else if (cur is JsonArray arr && int.TryParse(parts[i], NumberStyles.Integer, CultureInfo.InvariantCulture, out int idx) && idx >= 0 && idx < arr.Count)
                cur = arr[idx];
            else
                return null;
        }
        return cur;
    }

    private static string[] ExtractStringArray(JsonArray arr)
    {
        if (arr == null || arr.Count == 0) return Array.Empty<string>();
        var list = new List<string>(arr.Count);
        for (int i = 0; i < arr.Count; i++)
        {
            string s = arr[i]?.GetValue<string>();
            if (!string.IsNullOrEmpty(s)) list.Add(s);
        }
        return list.ToArray();
    }

    private static JsonObject MakeProp(string type, string desc) => new() { ["type"] = type, ["description"] = desc };
    private static JsonObject MakeArrayProp(string desc) => new() { ["type"] = "array", ["description"] = desc };
    private static JsonObject MakeError(string message) => new() { ["ok"] = false, ["error"] = message };

    private sealed class CompositePipelineAsyncJob : IAstraAsyncJob
    {
        private readonly AstraMcpCodeMode _engine;
        private readonly JsonArray _steps;
        private readonly string[] _returnVars;
        private readonly Dictionary<string, JsonNode> _vars = new(StringComparer.Ordinal);
        private int _stepIndex;
        private int _waitRemaining;
        private int _executedSteps;
        private JsonNode _lastOutput;
        private string _error;

        public string JobName => "arch_execute_pipeline";
        public float Progress01 => _steps.Count > 0 ? Math.Clamp((float)_stepIndex / _steps.Count, 0f, 1f) : 1f;
        public string StatusMessage => _error != null ? "Error: " + _error : $"Step {_stepIndex}/{_steps.Count}";

        public CompositePipelineAsyncJob(AstraMcpCodeMode engine, JsonArray steps, string[] returnVars)
        {
            _engine = engine;
            _steps = steps;
            _returnVars = returnVars;
        }

        public bool Step(float dt)
        {
            if (_waitRemaining > 0)
            {
                _waitRemaining--;
                return _stepIndex >= _steps.Count && _waitRemaining <= 0;
            }

            while (_stepIndex < _steps.Count)
            {
                if (_steps[_stepIndex] is not JsonObject step)
                {
                    _stepIndex++;
                    continue;
                }

                string kind = (step["kind"]?.GetValue<string>() ?? "op").ToLowerInvariant();
                if (kind == "wait_frames")
                {
                    int frames = Math.Clamp(step["frames"] != null ? step["frames"].GetValue<int>() : 1, 1, 600);
                    _stepIndex++;
                    _waitRemaining = frames - 1;
                    _executedSteps++;
                    return _stepIndex >= _steps.Count && _waitRemaining <= 0;
                }

                var single = new JsonArray { step.DeepClone() };
                _lastOutput = _engine.ExecuteStepBlock(single, _vars, ref _executedSteps, out _, out string err);
                if (err != null)
                {
                    _error = err;
                    throw new InvalidOperationException(err);
                }
                _stepIndex++;
            }

            return true;
        }

        public JsonNode BuildResult() => BuildFinalOutput(_executedSteps, _vars, _returnVars, _lastOutput);
        public void OnCancel() { }
    }
}
