namespace RubixPlatform;

public class AvatarConfig
{
    public int[] HeadColor { get; set; } = [245, 205, 48];
    public int[] TorsoColor { get; set; } = [13, 105, 172];
    public int[] LeftArmColor { get; set; } = [245, 205, 48];
    public int[] RightArmColor { get; set; } = [245, 205, 48];
    public int[] LeftLegColor { get; set; } = [75, 151, 75];
    public int[] RightLegColor { get; set; } = [75, 151, 75];
    public string HatType { get; set; } = "none";
    public int[] HatColor { get; set; } = [230, 50, 50];
}

public class UserAccount
{
    public long Id { get; set; }
    public string Username { get; set; } = "";
    public string DisplayName { get; set; } = "";
    public string PasswordHash { get; set; } = "";
    public string Bio { get; set; } = "Building worlds on Rubix!";
    public long RubixBalance { get; set; } = 1000;
    public AvatarConfig Avatar { get; set; } = new();
    public List<long> OwnedCatalogIds { get; set; } = [];
    public List<long> FriendIds { get; set; } = [];
    public List<long> PendingFriendRequests { get; set; } = [];
    public DateTime CreatedAt { get; set; } = DateTime.UtcNow;
}

public class ExperiencePlace
{
    public long Id { get; set; }
    public string Name { get; set; } = "";
    public string Description { get; set; } = "";
    public long CreatorId { get; set; }
    public string CreatorName { get; set; } = "Builderman";
    public string Genre { get; set; } = "Adventure";
    public string AccentColor { get; set; } = "#2563eb";
    public string PlaceFilePath { get; set; } = "";
    public long Visits { get; set; }
    public long Likes { get; set; }
    public long Dislikes { get; set; }
    public int MaxPlayers { get; set; } = 16;
    public DateTime UpdatedAt { get; set; } = DateTime.UtcNow;
}

public class CatalogItem
{
    public long Id { get; set; }
    public string Name { get; set; } = "";
    public string Description { get; set; } = "";
    public string Category { get; set; } = "Hat"; // Hat, Gear, GamePass
    public string HatType { get; set; } = "none";
    public int[] Color { get; set; } = [255, 210, 45];
    public long Price { get; set; }
    public long CreatorId { get; set; } = 1;
    public string CreatorName { get; set; } = "RubixOfficial";
    public long Sales { get; set; }
}

public class EconomyTransaction
{
    public long Id { get; set; }
    public long UserId { get; set; }
    public string Type { get; set; } = ""; // Purchase, CreatorPayout, DailyStipend
    public long Amount { get; set; }
    public string Description { get; set; } = "";
    public DateTime Timestamp { get; set; } = DateTime.UtcNow;
}

public class SocialGroup
{
    public long Id { get; set; }
    public string Name { get; set; } = "";
    public string Description { get; set; } = "";
    public long OwnerId { get; set; }
    public string OwnerName { get; set; } = "";
    public string Shout { get; set; } = "";
    public List<long> MemberIds { get; set; } = [];
    public DateTime CreatedAt { get; set; } = DateTime.UtcNow;
}

public class ChatMessageRecord
{
    public long Id { get; set; }
    public long FromUserId { get; set; }
    public string FromUsername { get; set; } = "";
    public string Channel { get; set; } = "global";
    public string Text { get; set; } = "";
    public DateTime Timestamp { get; set; } = DateTime.UtcNow;
}

public class GameServerInstance
{
    public string ServerId { get; set; } = "";
    public long PlaceId { get; set; }
    public string PlaceName { get; set; } = "";
    public string Host { get; set; } = "127.0.0.1";
    public int UdpPort { get; set; }
    public int ProcessId { get; set; }
    public int ActivePlayers { get; set; }
    public DateTime StartedAt { get; set; } = DateTime.UtcNow;
}

public class PlatformDatabase
{
    public long NextUserId { get; set; } = 100;
    public long NextPlaceId { get; set; } = 10;
    public long NextCatalogId { get; set; } = 20;
    public long NextGroupId { get; set; } = 10;
    public long NextTxId { get; set; } = 1;
    public long NextMsgId { get; set; } = 1;

    public List<UserAccount> Users { get; set; } = [];
    public List<ExperiencePlace> Places { get; set; } = [];
    public List<CatalogItem> Catalog { get; set; } = [];
    public List<EconomyTransaction> Transactions { get; set; } = [];
    public List<SocialGroup> Groups { get; set; } = [];
    public List<ChatMessageRecord> Messages { get; set; } = [];
}
