using System.Diagnostics;

namespace RubixPlatform;

public class MatchmakerService : IDisposable
{
    private readonly string _serverBinPath;
    private readonly string _playerBinPath;
    private readonly object _lock = new();
    private readonly Dictionary<string, (GameServerInstance Info, Process? Proc)> _servers = new();
    private int _nextPort = 53640;

    public MatchmakerService(string repoRoot)
    {
        _serverBinPath = Path.Combine(repoRoot, "bin", "rubix-server");
        _playerBinPath = Path.Combine(repoRoot, "bin", "rubix-player");
    }

    public List<GameServerInstance> ListServers()
    {
        lock (_lock)
        {
            PruneExited();
            return _servers.Values.Select(s => s.Info).ToList();
        }
    }

    public GameServerInstance GetOrSpawnServer(ExperiencePlace place)
    {
        lock (_lock)
        {
            PruneExited();
            var existing = _servers.Values.FirstOrDefault(s =>
                s.Info.PlaceId == place.Id && s.Info.ActivePlayers < place.MaxPlayers);
            if (existing.Info != null)
            {
                existing.Info.ActivePlayers++;
                return existing.Info;
            }

            int port = _nextPort++;
            if (_nextPort > 54000) _nextPort = 53640;
            var serverId = $"rcc-{place.Id}-{Guid.NewGuid().ToString("N")[..6]}";
            Process? proc = null;

            if (File.Exists(_serverBinPath))
            {
                var psi = new ProcessStartInfo
                {
                    FileName = _serverBinPath,
                    Arguments = $"--port {port} --place \"{place.PlaceFilePath}\"",
                    UseShellExecute = false,
                    RedirectStandardOutput = true,
                    RedirectStandardError = true,
                    CreateNoWindow = true
                };
                proc = Process.Start(psi);
            }

            var info = new GameServerInstance
            {
                ServerId = serverId,
                PlaceId = place.Id,
                PlaceName = place.Name,
                Host = "127.0.0.1",
                UdpPort = port,
                ProcessId = proc?.Id ?? 0,
                ActivePlayers = 1,
                StartedAt = DateTime.UtcNow
            };
            _servers[serverId] = (info, proc);
            return info;
        }
    }

    public bool TryLaunchNativePlayer(GameServerInstance server, UserAccount user, string avatarJson)
    {
        if (!File.Exists(_playerBinPath)) return false;
        try
        {
            var psi = new ProcessStartInfo
            {
                FileName = _playerBinPath,
                UseShellExecute = false
            };
            psi.ArgumentList.Add("--host"); psi.ArgumentList.Add(server.Host);
            psi.ArgumentList.Add("--port"); psi.ArgumentList.Add(server.UdpPort.ToString());
            psi.ArgumentList.Add("--user-id"); psi.ArgumentList.Add(user.Id.ToString());
            psi.ArgumentList.Add("--username"); psi.ArgumentList.Add(user.Username);
            psi.ArgumentList.Add("--avatar"); psi.ArgumentList.Add(avatarJson);
            Process.Start(psi);
            return true;
        }
        catch
        {
            return false;
        }
    }

    private void PruneExited()
    {
        var dead = _servers.Where(kv => kv.Value.Proc != null && kv.Value.Proc.HasExited)
                           .Select(kv => kv.Key).ToList();
        foreach (var k in dead) _servers.Remove(k);
    }

    public void Dispose()
    {
        lock (_lock)
        {
            foreach (var (_, (_, proc)) in _servers)
            {
                try { if (proc != null && !proc.HasExited) proc.Kill(); } catch { }
            }
            _servers.Clear();
        }
    }
}
