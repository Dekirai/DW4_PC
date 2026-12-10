using System.Globalization;

namespace DW4Online.Server;

/// <summary>
/// The test stack's ordered stop (tools/online_test/run.py, the world's restart scenarios W24 and W25 of SEAMLESS.md
/// 19.24): with Testing:StopFile set, the service stops as a service stop does (every hosted service's StopAsync: the
/// relay closes the world's connections) once that file exists. A process started without a console cannot be sent
/// Ctrl+C or Ctrl+Break, so the harness writes the file instead. A file that reads "warn N" stops after the restart
/// warning's final countdown of N seconds (<see cref="PlannedStop.StopWithWarning"/>, W24w; DW4Online 0.2.5); anything
/// else ("stop") at once, as before. Not registered without the setting.
/// </summary>
internal sealed class StopFileWatcher(string path, IHostApplicationLifetime lifetime, PlannedStop planned, ILogger<StopFileWatcher> log) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stop)
    {
        try
        {
            var empty = 0;
            while (!stop.IsCancellationRequested)
            {
                if (File.Exists(path))
                {
                    string text;
                    try
                    {
                        text = (await File.ReadAllTextAsync(path, stop)).Trim();
                    }
                    catch (IOException)
                    {
                        text = ""; // (still being written)
                    }
                    if (text.Length == 0 && ++empty < 5)
                    {
                        await Task.Delay(200, stop);
                        continue;
                    }
                    try
                    {
                        File.Delete(path);
                    }
                    catch (IOException)
                    {
                    }
                    if (text.StartsWith("warn ", StringComparison.Ordinal) &&
                        int.TryParse(text.AsSpan(5), NumberStyles.None, CultureInfo.InvariantCulture, out var seconds))
                    {
                        log.LogInformation("The stop file {Path} appeared: stopping in order after a warning of {Seconds} s", path, seconds);
                        planned.StopWithWarning(seconds);
                        return;
                    }
                    log.LogInformation("The stop file {Path} appeared: stopping in order", path);
                    lifetime.StopApplication();
                    return;
                }
                await Task.Delay(200, stop);
            }
        }
        catch (OperationCanceledException)
        {
        }
    }
}
