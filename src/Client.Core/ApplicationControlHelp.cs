using System.ComponentModel;

namespace DungeonRunners.Client;

public static class ApplicationControlHelp
{
    public const string Title = "Windows blocked the application";
    public const string Text = "Check Windows Security > Protection history for the blocked file. Use Repair to verify the game files, or ask your administrator about the application policy.";
    public const string RepositoryUrl = "https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher";
    public const string CommunityUrl = "https://discord.gg/hpXWhuS9Yj";
    public static bool AppliesTo(Exception error) => error is Win32Exception { NativeErrorCode: 4551 };
}
