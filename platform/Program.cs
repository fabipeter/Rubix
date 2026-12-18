using System.Text.Json;
using RubixPlatform;

var builder = WebApplication.CreateBuilder(args);

// Resolve repo root (parent of platform/)
var repoRoot = Directory.GetCurrentDirectory();
if (Path.GetFileName(repoRoot) == "platform")
{
    repoRoot = Directory.GetParent(repoRoot)!.FullName;
}

var store = new PlatformStore(repoRoot);
var matchmaker = new MatchmakerService(repoRoot);

builder.Services.AddSingleton(store);
builder.Services.AddSingleton(matchmaker);

var app = builder.Build();
app.UseDefaultFiles();
app.UseStaticFiles();

app.Lifetime.ApplicationStopping.Register(() => matchmaker.Dispose());

// ==================== HEALTH ====================
app.MapGet("/api/health", () => Results.Ok(new
{
    status = "ok",
    platform = "Rubix",
    stack = new { engine = "C++20 + Apple Metal + Luau VM", server = "C++20 RCCService UDP", backend = "C# ASP.NET Core (.NET 10)" }
}));

// ==================== AUTH & USERS ====================
app.MapPost("/api/auth/register", (RegisterReq req) =>
{
    if (string.IsNullOrWhiteSpace(req.Username) || string.IsNullOrWhiteSpace(req.Password))
        return Results.BadRequest(new { error = "Username and password required" });

    var res = store.Write<(UserAccount? User, string? Err)>(db =>
    {
        if (db.Users.Any(u => u.Username.Equals(req.Username, StringComparison.OrdinalIgnoreCase)))
            return (null, "Username already exists");
        var u = new UserAccount
        {
            Id = db.NextUserId++,
            Username = req.Username.Trim(),
            DisplayName = req.Username.Trim(),
            PasswordHash = PlatformStore.HashPassword(req.Password),
            RubixBalance = 1000
        };
        db.Users.Add(u);
        return (u, null);
    });
    if (res.Err != null) return Results.Conflict(new { error = res.Err });
    var token = store.CreateSession(res.User!.Id);
    return Results.Ok(new { token, user = SanitizeUser(res.User) });
});

app.MapPost("/api/auth/login", (LoginReq req) =>
{
    var user = store.Read(db => db.Users.FirstOrDefault(u =>
        u.Username.Equals(req.Username, StringComparison.OrdinalIgnoreCase) &&
        u.PasswordHash == PlatformStore.HashPassword(req.Password)));
    if (user == null) return Results.Unauthorized();
    var token = store.CreateSession(user.Id);
    return Results.Ok(new { token, user = SanitizeUser(user) });
});

app.MapGet("/api/users", () => Results.Ok(store.Read(db => db.Users.Select(SanitizeUser).ToList())));

app.MapGet("/api/users/{id:long}", (long id) =>
{
    var u = store.Read(db => db.Users.FirstOrDefault(x => x.Id == id));
    return u == null ? Results.NotFound() : Results.Ok(SanitizeUser(u));
});

// ==================== AVATARS ====================
app.MapPut("/api/avatar/{userId:long}", (long userId, AvatarConfig av) =>
{
    var updated = store.Write(db =>
    {
        var u = db.Users.FirstOrDefault(x => x.Id == userId);
        if (u == null) return null;
        u.Avatar = av;
        return SanitizeUser(u);
    });
    return updated == null ? Results.NotFound() : Results.Ok(updated);
});

// ==================== EXPERIENCES / PLACES ====================
app.MapGet("/api/places", (string? q, string? genre) =>
{
    var places = store.Read(db =>
    {
        IEnumerable<ExperiencePlace> list = db.Places;
        if (!string.IsNullOrWhiteSpace(q))
            list = list.Where(p => p.Name.Contains(q, StringComparison.OrdinalIgnoreCase) ||
                                   p.Description.Contains(q, StringComparison.OrdinalIgnoreCase));
        if (!string.IsNullOrWhiteSpace(genre) && genre != "All")
            list = list.Where(p => p.Genre.Equals(genre, StringComparison.OrdinalIgnoreCase));
        return list.OrderByDescending(p => p.Visits).ToList();
    });
    return Results.Ok(places);
});

app.MapGet("/api/places/{id:long}", (long id) =>
{
    var p = store.Read(db => db.Places.FirstOrDefault(x => x.Id == id));
    return p == null ? Results.NotFound() : Results.Ok(p);
});

app.MapGet("/api/places/{id:long}/data", (long id) =>
{
    var p = store.Read(db => db.Places.FirstOrDefault(x => x.Id == id));
    if (p == null || !File.Exists(p.PlaceFilePath)) return Results.NotFound();
    return Results.Text(File.ReadAllText(p.PlaceFilePath), "application/json");
});

app.MapPost("/api/places/publish", async (HttpRequest httpReq) =>
{
    using var reader = new StreamReader(httpReq.Body);
    var rawJson = await reader.ReadToEndAsync();
    if (string.IsNullOrWhiteSpace(rawJson)) return Results.BadRequest(new { error = "Empty place payload" });

    string name = "Published Rubix Place";
    string desc = "Created in Rubix Studio";
    try
    {
        using var doc = JsonDocument.Parse(rawJson);
        if (doc.RootElement.TryGetProperty("placeName", out var pn)) name = pn.GetString() ?? name;
        if (doc.RootElement.TryGetProperty("placeDescription", out var pd)) desc = pd.GetString() ?? desc;
    }
    catch
    {
        return Results.BadRequest(new { error = "Invalid place JSON" });
    }

    var place = store.Write(db =>
    {
        var id = db.NextPlaceId++;
        var path = Path.Combine(store.PlacesDir, $"place_{id}.rubix.json");
        File.WriteAllText(path, rawJson);
        var exp = new ExperiencePlace
        {
            Id = id,
            Name = name,
            Description = desc,
            CreatorId = 1,
            CreatorName = "Builderman",
            Genre = "Community",
            AccentColor = "#8b5cf6",
            PlaceFilePath = path,
            Visits = 1,
            Likes = 1
        };
        db.Places.Add(exp);
        return exp;
    });
    return Results.Ok(place);
});

app.MapPost("/api/places/{id:long}/vote", (long id, VoteReq req) =>
{
    var p = store.Write(db =>
    {
        var exp = db.Places.FirstOrDefault(x => x.Id == id);
        if (exp == null) return null;
        if (req.Up) exp.Likes++; else exp.Dislikes++;
        return exp;
    });
    return p == null ? Results.NotFound() : Results.Ok(p);
});

// ==================== MATCHMAKING & DISTRIBUTED GAME SERVERS ====================
app.MapGet("/api/matchmaking/servers", () => Results.Ok(matchmaker.ListServers()));

app.MapPost("/api/matchmaking/join/{placeId:long}", (long placeId, JoinGameReq? req) =>
{
    var place = store.Write(db =>
    {
        var exp = db.Places.FirstOrDefault(x => x.Id == placeId);
        if (exp != null) exp.Visits++;
        return exp;
    });
    if (place == null) return Results.NotFound(new { error = "Place not found" });

    var userId = req?.UserId ?? 1;
    var user = store.Read(db => db.Users.FirstOrDefault(u => u.Id == userId)) ?? store.Read(db => db.Users[0]);
    var server = matchmaker.GetOrSpawnServer(place);

    var avatarJson = JsonSerializer.Serialize(user.Avatar, new JsonSerializerOptions { PropertyNamingPolicy = JsonNamingPolicy.CamelCase });
    bool launchedNative = false;
    if (req?.LaunchNative == true)
    {
        launchedNative = matchmaker.TryLaunchNativePlayer(server, user, avatarJson);
    }

    return Results.Ok(new
    {
        server,
        launchedNative,
        launchCommand = $"./bin/rubix-player --host {server.Host} --port {server.UdpPort} --user-id {user.Id} --username \"{user.Username}\""
    });
});

// ==================== VIRTUAL ECONOMY (RUBIX / RBX) ====================
app.MapGet("/api/economy/catalog", () => Results.Ok(store.Read(db => db.Catalog.ToList())));

app.MapPost("/api/economy/buy", (BuyReq req) =>
{
    var result = store.Write<(bool Ok, string Msg, long Balance)>(db =>
    {
        var user = db.Users.FirstOrDefault(u => u.Id == req.UserId);
        var item = db.Catalog.FirstOrDefault(c => c.Id == req.CatalogId);
        if (user == null || item == null) return (false, "User or item not found", 0);
        if (user.OwnedCatalogIds.Contains(item.Id)) return (false, "Item already owned", user.RubixBalance);
        if (user.RubixBalance < item.Price) return (false, "Insufficient Rubix (RBX) balance", user.RubixBalance);

        user.RubixBalance -= item.Price;
        user.OwnedCatalogIds.Add(item.Id);
        item.Sales++;

        db.Transactions.Add(new EconomyTransaction
        {
            Id = db.NextTxId++, UserId = user.Id, Type = "Purchase",
            Amount = -item.Price, Description = $"Purchased {item.Name}"
        });

        // 70% creator payout
        var creator = db.Users.FirstOrDefault(u => u.Id == item.CreatorId);
        if (creator != null && creator.Id != user.Id)
        {
            long payout = (long)(item.Price * 0.7);
            creator.RubixBalance += payout;
            db.Transactions.Add(new EconomyTransaction
            {
                Id = db.NextTxId++, UserId = creator.Id, Type = "CreatorPayout",
                Amount = payout, Description = $"70% royalty from {item.Name}"
            });
        }
        return (true, $"Purchased {item.Name}!", user.RubixBalance);
    });
    return result.Ok ? Results.Ok(new { message = result.Msg, balance = result.Balance })
                     : Results.BadRequest(new { error = result.Msg, balance = result.Balance });
});

app.MapPost("/api/economy/stipend/{userId:long}", (long userId) =>
{
    var res = store.Write<(bool Ok, long Balance)>(db =>
    {
        var u = db.Users.FirstOrDefault(x => x.Id == userId);
        if (u == null) return (false, 0);
        u.RubixBalance += 250;
        db.Transactions.Add(new EconomyTransaction
        {
            Id = db.NextTxId++, UserId = u.Id, Type = "DailyStipend",
            Amount = 250, Description = "Daily Rubix Builder Stipend"
        });
        return (true, u.RubixBalance);
    });
    return res.Ok ? Results.Ok(new { balance = res.Balance, added = 250 }) : Results.NotFound();
});

app.MapGet("/api/economy/transactions/{userId:long}", (long userId) =>
    Results.Ok(store.Read(db => db.Transactions.Where(t => t.UserId == userId).OrderByDescending(t => t.Timestamp).Take(50).ToList())));

// ==================== SOCIAL (FRIENDS, GROUPS, CHAT) ====================
app.MapPost("/api/social/friends/add", (FriendReq req) =>
{
    var ok = store.Write(db =>
    {
        var a = db.Users.FirstOrDefault(u => u.Id == req.UserId);
        var b = db.Users.FirstOrDefault(u => u.Id == req.TargetUserId);
        if (a == null || b == null || a.Id == b.Id) return false;
        if (!a.FriendIds.Contains(b.Id)) a.FriendIds.Add(b.Id);
        if (!b.FriendIds.Contains(a.Id)) b.FriendIds.Add(a.Id);
        return true;
    });
    return ok ? Results.Ok(new { status = "friends" }) : Results.BadRequest();
});

app.MapGet("/api/social/groups", () => Results.Ok(store.Read(db => db.Groups.ToList())));

app.MapPost("/api/social/groups/create", (CreateGroupReq req) =>
{
    if (string.IsNullOrWhiteSpace(req.Name)) return Results.BadRequest(new { error = "Group name required" });
    var grp = store.Write(db =>
    {
        var owner = db.Users.FirstOrDefault(u => u.Id == req.OwnerId);
        var g = new SocialGroup
        {
            Id = db.NextGroupId++,
            Name = req.Name.Trim(),
            Description = req.Description ?? "",
            OwnerId = req.OwnerId,
            OwnerName = owner?.Username ?? "User",
            Shout = "Group created!",
            MemberIds = [req.OwnerId]
        };
        db.Groups.Add(g);
        return g;
    });
    return Results.Ok(grp);
});

app.MapPost("/api/social/groups/{groupId:long}/join", (long groupId, JoinGroupReq req) =>
{
    var grp = store.Write(db =>
    {
        var g = db.Groups.FirstOrDefault(x => x.Id == groupId);
        if (g == null) return null;
        if (!g.MemberIds.Contains(req.UserId)) g.MemberIds.Add(req.UserId);
        return g;
    });
    return grp == null ? Results.NotFound() : Results.Ok(grp);
});

app.MapPost("/api/social/groups/{groupId:long}/shout", (long groupId, ShoutReq req) =>
{
    var grp = store.Write(db =>
    {
        var g = db.Groups.FirstOrDefault(x => x.Id == groupId);
        if (g == null) return null;
        g.Shout = req.Text;
        return g;
    });
    return grp == null ? Results.NotFound() : Results.Ok(grp);
});

app.MapGet("/api/social/messages", () => Results.Ok(store.Read(db => db.Messages.TakeLast(50).ToList())));

app.MapPost("/api/social/messages", (SendMsgReq req) =>
{
    var msg = store.Write(db =>
    {
        var u = db.Users.FirstOrDefault(x => x.Id == req.UserId);
        var m = new ChatMessageRecord
        {
            Id = db.NextMsgId++,
            FromUserId = req.UserId,
            FromUsername = u?.Username ?? "Guest",
            Channel = "global",
            Text = req.Text
        };
        db.Messages.Add(m);
        return m;
    });
    return Results.Ok(msg);
});

app.Urls.Add("http://127.0.0.1:5000");
app.Run();

static object SanitizeUser(UserAccount u) => new
{
    u.Id, u.Username, u.DisplayName, u.Bio, u.RubixBalance,
    u.Avatar, u.OwnedCatalogIds, u.FriendIds, u.CreatedAt
};

record RegisterReq(string Username, string Password);
record LoginReq(string Username, string Password);
record VoteReq(bool Up);
record JoinGameReq(long UserId = 1, bool LaunchNative = false);
record BuyReq(long UserId, long CatalogId);
record FriendReq(long UserId, long TargetUserId);
record CreateGroupReq(long OwnerId, string Name, string? Description);
record JoinGroupReq(long UserId);
record ShoutReq(string Text);
record SendMsgReq(long UserId, string Text);
