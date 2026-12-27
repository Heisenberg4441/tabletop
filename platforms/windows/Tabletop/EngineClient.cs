using System.Diagnostics;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Tabletop;

public sealed class EngineClient : IDisposable
{
    private readonly Process process;
    private readonly SemaphoreSlim gate = new(1, 1);
    private readonly string saves;
    private static readonly Encoding Utf8 = new UTF8Encoding(false);
    private static readonly string DefaultSaves = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Tabletop");

    public EngineClient(string? saveDirectory = null)
    {
        saves = saveDirectory ?? DefaultSaves;
        Directory.CreateDirectory(saves);
        var executable = Environment.GetEnvironmentVariable("TABLETOP_ENGINE")
            ?? Path.Combine(AppContext.BaseDirectory, "engine", "Tabletop.exe");
        if (!File.Exists(executable))
            throw new FileNotFoundException($"The Tabletop engine was not found at '{executable}'. Extract the entire Windows archive before launching Tabletop.exe.", executable);
        process = new Process
        {
            StartInfo = new ProcessStartInfo(executable)
            {
                RedirectStandardInput = true,
                RedirectStandardOutput = true,
                RedirectStandardError = false,
                UseShellExecute = false,
                CreateNoWindow = true,
                WorkingDirectory = AppContext.BaseDirectory,
                StandardOutputEncoding = Utf8,
                StandardInputEncoding = Utf8,
            },
            EnableRaisingEvents = true,
        };
        try { process.Start(); }
        catch (Exception error)
        {
            process.Dispose();
            throw new InvalidOperationException($"Could not start the Tabletop engine at '{executable}'. Extract the entire Windows archive, including the engine folder and DLL files. {error.Message}", error);
        }
    }

    public async Task<JsonObject> Send(string game, string action, Action<JsonObject>? configure = null)
    {
        var request = new JsonObject { ["game"] = game, ["action"] = action };
        configure?.Invoke(request);
        await gate.WaitAsync();
        try
        {
            await process.StandardInput.WriteLineAsync(request.ToJsonString());
            await process.StandardInput.FlushAsync();
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(90));
            var line = await process.StandardOutput.ReadLineAsync(timeout.Token);
            if (line is null) throw new InvalidOperationException("The Tabletop engine stopped unexpectedly.");
            var response = JsonNode.Parse(line)!.AsObject();
            if (response["ok"]?.GetValue<bool>() != true)
                throw new InvalidDataException(response["error"]?.ToJsonString() ?? "Engine error");
            if (action is not "state" and not "restore") Save(game, response["saved"]?.ToJsonString());
            return response;
        }
        catch (OperationCanceledException)
        {
            process.Kill(true);
            throw new TimeoutException("The Tabletop engine timed out. Reopen the game to retry.");
        }
        finally { gate.Release(); }
    }

    public async Task<JsonObject> RestoreOrState(string game)
    {
        var file = Path.Combine(saves, game + ".json");
        if (File.Exists(file))
        {
            try
            {
                var saved = JsonNode.Parse(await File.ReadAllTextAsync(file));
                return await Send(game, "restore", r => r["saved"] = saved);
            }
            catch (Exception error) when (error is JsonException or InvalidDataException)
            {
                File.Move(file, file + "." + Guid.NewGuid().ToString("N") + ".bak");
            }
        }
        return await Send(game, "new");
    }

    private void Save(string game, string? state)
    {
        if (state is null) return;
        var path = Path.Combine(saves, game + ".json");
        var temp = path + "." + Guid.NewGuid().ToString("N");
        try
        {
            File.WriteAllText(temp, state, Utf8);
            File.Move(temp, path, true);
        }
        finally { File.Delete(temp); }
    }

    public void Dispose()
    {
        try { process.Kill(true); } catch { }
        process.Dispose();
    }
}
