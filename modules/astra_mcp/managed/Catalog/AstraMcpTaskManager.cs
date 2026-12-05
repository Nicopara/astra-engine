using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Text.Json.Nodes;

namespace Astra.Mcp;

public enum AstraMcpTaskState : byte
{
    Working = 0,
    Completed = 1,
    Failed = 2,
    Cancelled = 3,
    InputRequired = 4,
}

/// <summary>
/// Frame-stepped job interface for async engine/game tasks.
/// </summary>
public interface IAstraAsyncJob
{
    string JobName { get; }
    float Progress01 { get; }
    string StatusMessage { get; }
    bool Step(float dt);
    JsonNode BuildResult();
    void OnCancel();
}

/// <summary>
/// Optional extension for jobs that pause mid-flight for MCP 2.0 tasks/update (input_required).
/// </summary>
public interface IAstraInteractiveAsyncJob : IAstraAsyncJob
{
    bool IsWaitingForInput { get; }
    JsonObject GetPendingInputRequest();
    bool TrySubmitInput(JsonObject input, out string error);
}

public sealed class AstraMcpTaskRecord
{
    public string TaskId;
    public string OperationName;
    public AstraMcpTaskState State;
    public float Progress01;
    public string StatusMessage;
    public string CreatedUtc;
    public string UpdatedUtc;
    public JsonNode Result;
    public string Error;
    public JsonObject PendingInputRequest;
    public int PollIntervalMs = 250;
    public int TtlMs = 300000;
    internal IAstraAsyncJob Job;

    public static string FormatStatus(AstraMcpTaskState state) => state switch
    {
        AstraMcpTaskState.Working => "working",
        AstraMcpTaskState.Completed => "completed",
        AstraMcpTaskState.Failed => "failed",
        AstraMcpTaskState.Cancelled => "cancelled",
        AstraMcpTaskState.InputRequired => "input_required",
        _ => "working",
    };

    public JsonObject ToJson(bool includeResult) => ToJson(includeResult, PollIntervalMs, TtlMs);

    public JsonObject ToJson(bool includeResult, int pollIntervalMs, int ttlMs = 300000)
    {
        var obj = new JsonObject
        {
            ["taskId"] = TaskId,
            ["operation"] = OperationName,
            ["status"] = FormatStatus(State),
            ["progress"] = Math.Round(Progress01, 3),
            ["statusMessage"] = StatusMessage ?? "",
            ["createdAt"] = CreatedUtc,
            ["updatedAt"] = UpdatedUtc,
            ["ttlMs"] = ttlMs,
        };

        if (State == AstraMcpTaskState.Working || State == AstraMcpTaskState.InputRequired)
            obj["pollIntervalMs"] = pollIntervalMs;

        if (State == AstraMcpTaskState.InputRequired && PendingInputRequest != null)
            obj["inputRequest"] = PendingInputRequest.DeepClone();

        if (State == AstraMcpTaskState.Failed && !string.IsNullOrEmpty(Error))
            obj["error"] = Error;

        if (includeResult && State == AstraMcpTaskState.Completed && Result != null)
            obj["result"] = Result.DeepClone();

        return obj;
    }

    internal AstraMcpTaskRecord CloneSnapshot()
    {
        return new AstraMcpTaskRecord
        {
            TaskId = TaskId,
            OperationName = OperationName,
            State = State,
            Progress01 = Progress01,
            StatusMessage = StatusMessage,
            CreatedUtc = CreatedUtc,
            UpdatedUtc = UpdatedUtc,
            Result = Result?.DeepClone(),
            Error = Error,
            PendingInputRequest = PendingInputRequest?.DeepClone() as JsonObject,
            PollIntervalMs = PollIntervalMs,
            TtlMs = TtlMs,
        };
    }
}

/// <summary>
/// Thread-safe async task manager implementing MCP 2.0 (2026-07-28)
/// io.modelcontextprotocol/tasks lifecycle (working, input_required, completed, failed, cancelled).
/// </summary>
public sealed class AstraMcpTaskManager
{
    private readonly object _sync = new();
    private readonly Dictionary<string, AstraMcpTaskRecord> _tasks = new(StringComparer.Ordinal);
    private readonly List<string> _activeIds = new(16);
    private readonly Stopwatch _budgetSw = new();
    private int _nextSeq;

    public event Action<AstraMcpTaskRecord> OnTaskStatusChanged;

    public int ActiveTaskCount { get { lock (_sync) return _activeIds.Count; } }
    public int TotalTaskCount { get { lock (_sync) return _tasks.Count; } }

    public AstraMcpTaskRecord StartTask(string operationName, IAstraAsyncJob job)
    {
        if (job == null) throw new ArgumentNullException(nameof(job));

        AstraMcpTaskRecord snapshot;
        lock (_sync)
        {
            _nextSeq++;
            string id = "task_" + _nextSeq.ToString("0000") + "_" + Guid.NewGuid().ToString("N").Substring(0, 6);
            string now = DateTime.UtcNow.ToString("O");

            AstraMcpTaskState initialState = AstraMcpTaskState.Working;
            JsonObject pendingInput = null;
            if (job is IAstraInteractiveAsyncJob interactive && interactive.IsWaitingForInput)
            {
                initialState = AstraMcpTaskState.InputRequired;
                pendingInput = interactive.GetPendingInputRequest();
            }

            var rec = new AstraMcpTaskRecord
            {
                TaskId = id,
                OperationName = string.IsNullOrEmpty(operationName) ? job.JobName : operationName,
                State = initialState,
                Progress01 = Math.Clamp(job.Progress01, 0f, 1f),
                StatusMessage = job.StatusMessage ?? "Started",
                CreatedUtc = now,
                UpdatedUtc = now,
                PendingInputRequest = pendingInput,
                Job = job,
            };

            _tasks[id] = rec;
            _activeIds.Add(id);
            snapshot = rec.CloneSnapshot();
        }

        OnTaskStatusChanged?.Invoke(snapshot);
        return snapshot;
    }

    public bool TryGetTask(string taskId, out AstraMcpTaskRecord record)
    {
        lock (_sync)
        {
            if (_tasks.TryGetValue(taskId ?? "", out var found))
            {
                record = found.CloneSnapshot();
                return true;
            }
            record = null;
            return false;
        }
    }

    public bool UpdateTaskInput(string taskId, JsonObject input, out AstraMcpTaskRecord record, out string error)
    {
        AstraMcpTaskRecord snapshot;
        error = null;
        lock (_sync)
        {
            if (!_tasks.TryGetValue(taskId ?? "", out var rec))
            {
                record = null;
                error = "Unknown taskId: " + taskId;
                return false;
            }

            if (rec.State != AstraMcpTaskState.InputRequired)
            {
                record = rec.CloneSnapshot();
                error = $"Task '{taskId}' is in state '{AstraMcpTaskRecord.FormatStatus(rec.State)}' and is not awaiting input.";
                return false;
            }

            if (rec.Job is not IAstraInteractiveAsyncJob interactive)
            {
                record = rec.CloneSnapshot();
                error = $"Task '{taskId}' does not support interactive input updates.";
                return false;
            }

            if (!interactive.TrySubmitInput(input ?? new JsonObject(), out error))
            {
                record = rec.CloneSnapshot();
                error = string.IsNullOrWhiteSpace(error) ? "Input validation failed." : error;
                return false;
            }

            rec.State = interactive.IsWaitingForInput ? AstraMcpTaskState.InputRequired : AstraMcpTaskState.Working;
            rec.PendingInputRequest = interactive.IsWaitingForInput ? interactive.GetPendingInputRequest() : null;
            rec.StatusMessage = interactive.StatusMessage ?? "Input received";
            rec.UpdatedUtc = DateTime.UtcNow.ToString("O");
            snapshot = rec.CloneSnapshot();
        }

        OnTaskStatusChanged?.Invoke(snapshot);
        record = snapshot;
        return true;
    }

    public bool CancelTask(string taskId)
    {
        AstraMcpTaskRecord snapshot;
        IAstraAsyncJob jobToCancel;

        lock (_sync)
        {
            if (!_tasks.TryGetValue(taskId ?? "", out var rec)) return false;
            if (rec.State != AstraMcpTaskState.Working && rec.State != AstraMcpTaskState.InputRequired) return false;

            jobToCancel = rec.Job;
            rec.State = AstraMcpTaskState.Cancelled;
            rec.StatusMessage = "Cancelled by client";
            rec.PendingInputRequest = null;
            rec.UpdatedUtc = DateTime.UtcNow.ToString("O");
            rec.Job = null;
            _activeIds.Remove(taskId);
            snapshot = rec.CloneSnapshot();
        }

        try { jobToCancel?.OnCancel(); } catch { }
        OnTaskStatusChanged?.Invoke(snapshot);
        return true;
    }

    public JsonObject BuildTaskListJson()
    {
        var arr = new JsonArray();
        int activeCount;
        int totalCount;
        lock (_sync)
        {
            activeCount = _activeIds.Count;
            totalCount = _tasks.Count;
            foreach (var kv in _tasks)
                arr.Add(kv.Value.ToJson(includeResult: false));
        }
        return new JsonObject
        {
            ["activeCount"] = activeCount,
            ["totalCount"] = totalCount,
            ["tasks"] = arr,
        };
    }

    public void TickBudgeted(float dt, double maxMsPerFrame)
    {
        List<string> snapshotIds;
        lock (_sync)
        {
            if (_activeIds.Count == 0) return;
            snapshotIds = new List<string>(_activeIds);
        }

        _budgetSw.Restart();
        for (int i = snapshotIds.Count - 1; i >= 0; i--)
        {
            string id = snapshotIds[i];
            IAstraAsyncJob job;
            AstraMcpTaskState prevState;

            lock (_sync)
            {
                if (!_tasks.TryGetValue(id, out var rec) || rec.Job == null)
                {
                    _activeIds.Remove(id);
                    continue;
                }
                if (rec.State == AstraMcpTaskState.InputRequired)
                    continue;

                job = rec.Job;
                prevState = rec.State;
            }

            AstraMcpTaskRecord changedSnapshot = null;
            try
            {
                if (job is IAstraInteractiveAsyncJob interactivePre && interactivePre.IsWaitingForInput)
                {
                    lock (_sync)
                    {
                        if (_tasks.TryGetValue(id, out var rec))
                        {
                            rec.State = AstraMcpTaskState.InputRequired;
                            rec.PendingInputRequest = interactivePre.GetPendingInputRequest();
                            rec.StatusMessage = job.StatusMessage;
                            rec.UpdatedUtc = DateTime.UtcNow.ToString("O");
                            if (prevState != rec.State)
                                changedSnapshot = rec.CloneSnapshot();
                        }
                    }
                    if (changedSnapshot != null) OnTaskStatusChanged?.Invoke(changedSnapshot);
                    continue;
                }

                bool done = job.Step(dt);

                lock (_sync)
                {
                    if (_tasks.TryGetValue(id, out var rec) && rec.Job == job)
                    {
                        rec.Progress01 = Math.Clamp(job.Progress01, 0f, 1f);
                        rec.StatusMessage = job.StatusMessage;
                        rec.UpdatedUtc = DateTime.UtcNow.ToString("O");

                        if (done)
                        {
                            rec.Result = job.BuildResult();
                            rec.Progress01 = 1.0f;
                            rec.State = AstraMcpTaskState.Completed;
                            rec.PendingInputRequest = null;
                            rec.Job = null;
                            _activeIds.Remove(id);
                            changedSnapshot = rec.CloneSnapshot();
                        }
                        else if (job is IAstraInteractiveAsyncJob interactivePost && interactivePost.IsWaitingForInput)
                        {
                            rec.State = AstraMcpTaskState.InputRequired;
                            rec.PendingInputRequest = interactivePost.GetPendingInputRequest();
                            if (prevState != rec.State)
                                changedSnapshot = rec.CloneSnapshot();
                        }
                    }
                }
            }
            catch (Exception ex)
            {
                lock (_sync)
                {
                    if (_tasks.TryGetValue(id, out var rec))
                    {
                        rec.State = AstraMcpTaskState.Failed;
                        rec.Error = ex.Message;
                        rec.StatusMessage = "Failed: " + ex.Message;
                        rec.PendingInputRequest = null;
                        rec.UpdatedUtc = DateTime.UtcNow.ToString("O");
                        rec.Job = null;
                        _activeIds.Remove(id);
                        changedSnapshot = rec.CloneSnapshot();
                    }
                }
            }

            if (changedSnapshot != null)
                OnTaskStatusChanged?.Invoke(changedSnapshot);

            if (_budgetSw.Elapsed.TotalMilliseconds >= maxMsPerFrame)
                break;
        }
    }
}
