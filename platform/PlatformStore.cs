using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace RubixPlatform;

public class PlatformStore
{
    private readonly string _dbPath;
    private readonly string _placesDir;
    private readonly object _lock = new();
    private readonly Dictionary<string, long> _sessions = new();
    private PlatformDatabase _db = new();

    private static readonly JsonSerializerOptions JsonOpts = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase
    };

    public PlatformStore(string repoRoot)
    {
        var dataDir = Path.Combine(repoRoot, "platform", "data");
        _placesDir = Path.Combine(repoRoot, "places");
        Directory.CreateDirectory(dataDir);
        Directory.CreateDirectory(_placesDir);
        _dbPath = Path.Combine(dataDir, "rubix_db.json");
        LoadOrSeed();
    }

    public string PlacesDir => _placesDir;

    public static string HashPassword(string pw)
    {
        var bytes = SHA256.HashData(Encoding.UTF8.GetBytes("rubix_salt_" + pw));
        return Convert.ToHexString(bytes);
    }

    private void LoadOrSeed()
    {
        if (File.Exists(_dbPath))
        {
            try
            {
                var json = File.ReadAllText(_dbPath);
                var loaded = JsonSerializer.Deserialize<PlatformDatabase>(json, JsonOpts);
                if (loaded != null && loaded.Users.Count > 0)
                {
                    _db = loaded;
                    return;
                }
            }
            catch { /* fall through to seed */ }
        }

        _db = new PlatformDatabase
        {
            Users =
            [
                new UserAccount
                {
                    Id = 1, Username = "Builderman", DisplayName = "Builderman",
                    PasswordHash = HashPassword("rubix123"), RubixBalance = 50000,
                    Bio = "Founder & Chief Architect of Rubix.",
                    Avatar = new AvatarConfig { TorsoColor = [235, 110, 20], HatType = "crown", HatColor = [255, 210, 45] },
                    OwnedCatalogIds = [1, 2, 3, 4], FriendIds = [2]
                },
                new UserAccount
                {
                    Id = 2, Username = "PlayerOne", DisplayName = "PlayerOne",
                    PasswordHash = HashPassword("password"), RubixBalance = 2500,
                    Bio = "Obby speedrunner & Luau scripter.",
                    Avatar = new AvatarConfig { TorsoColor = [13, 105, 172], HatType = "visor", HatColor = [0, 220, 255] },
                    OwnedCatalogIds = [3], FriendIds = [1]
                }
            ],
            Places =
            [
                new ExperiencePlace
                {
                    Id = 1, Name = "Mega Neon Obby", CreatorId = 1, CreatorName = "Builderman",
                    Description = "Jump across moving Luau-scripted neon platforms and dodge kill bricks!",
                    Genre = "Obby", AccentColor = "#0ea5e9",
                    PlaceFilePath = Path.Combine(_placesDir, "obby.rubix.json"),
                    Visits = 14820, Likes = 2310, Dislikes = 45
                },
                new ExperiencePlace
                {
                    Id = 2, Name = "Classic Crossroads", CreatorId = 1, CreatorName = "Builderman",
                    Description = "Explore the iconic Rubix arena with a dynamic Luau day/night cycle and bounce pads.",
                    Genre = "Adventure", AccentColor = "#10b981",
                    PlaceFilePath = Path.Combine(_placesDir, "crossroads.rubix.json"),
                    Visits = 9410, Likes = 1640, Dislikes = 22
                },
                new ExperiencePlace
                {
                    Id = 3, Name = "Skyblock Dropper Tycoon", CreatorId = 2, CreatorName = "PlayerOne",
                    Description = "Automated Luau block droppers and physics conveyor platforming.",
                    Genre = "Tycoon", AccentColor = "#f59e0b",
                    PlaceFilePath = Path.Combine(_placesDir, "tycoon.rubix.json"),
                    Visits = 5280, Likes = 890, Dislikes = 19
                }
            ],
            Catalog =
            [
                new CatalogItem { Id = 1, Name = "Classic Crimson Top Hat", Description = "A timeless Rubix gentleman's hat.", Category = "Hat", HatType = "top_hat", Color = [200, 35, 45], Price = 250, Sales = 412 },
                new CatalogItem { Id = 2, Name = "Dominus Golden Crown", Description = "Radiant neon crown for elite builders.", Category = "Hat", HatType = "crown", Color = [255, 210, 45], Price = 1200, Sales = 89 },
                new CatalogItem { Id = 3, Name = "Cyber Neon Visor", Description = "Futuristic glowing visor.", Category = "Hat", HatType = "visor", Color = [0, 220, 255], Price = 400, Sales = 735 },
                new CatalogItem { Id = 4, Name = "Celestial Halo", Description = "Hovering golden halo accessory.", Category = "Hat", HatType = "halo", Color = [255, 245, 130], Price = 800, Sales = 194 },
                new CatalogItem { Id = 5, Name = "Midnight Obsidian Top Hat", Description = "Stealthy matte black top hat.", Category = "Hat", HatType = "top_hat", Color = [30, 32, 40], Price = 350, Sales = 260 },
                new CatalogItem { Id = 6, Name = "VIP Speed Coil Pass", Description = "Game Pass: unlocks VIP badge & perks.", Category = "GamePass", HatType = "none", Color = [245, 158, 11], Price = 500, Sales = 152 }
            ],
            Groups =
            [
                new SocialGroup
                {
                    Id = 1, Name = "Rubix Core Builders", Description = "Official community for Luau scripters & 3D world creators.",
                    OwnerId = 1, OwnerName = "Builderman", Shout = "Welcome to Rubix! Publish your first place from Rubix Studio!",
                    MemberIds = [1, 2]
                },
                new SocialGroup
                {
                    Id = 2, Name = "Obby Speedrunners Club", Description = "Compete for fastest times on Mega Neon Obby.",
                    OwnerId = 2, OwnerName = "PlayerOne", Shout = "New world record: 18.4s!",
                    MemberIds = [2]
                }
            ],
            Messages =
            [
                new ChatMessageRecord { Id = 1, FromUserId = 1, FromUsername = "Builderman", Channel = "global", Text = "Welcome to Rubix! Try launching Mega Neon Obby or open Rubix Studio." }
            ]
        };
        Save();
    }

    private void Save()
    {
        File.WriteAllText(_dbPath, JsonSerializer.Serialize(_db, JsonOpts));
    }

    public T Read<T>(Func<PlatformDatabase, T> fn)
    {
        lock (_lock) return fn(_db);
    }

    public T Write<T>(Func<PlatformDatabase, T> fn)
    {
        lock (_lock)
        {
            var res = fn(_db);
            Save();
            return res;
        }
    }

    public string CreateSession(long userId)
    {
        var token = Convert.ToHexString(RandomNumberGenerator.GetBytes(16));
        lock (_lock) _sessions[token] = userId;
        return token;
    }

    public long? ResolveSession(string? token)
    {
        if (string.IsNullOrWhiteSpace(token)) return null;
        lock (_lock) return _sessions.TryGetValue(token, out var uid) ? uid : null;
    }
}
