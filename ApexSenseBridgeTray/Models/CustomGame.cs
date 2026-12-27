namespace ApexSenseBridgeTray.Models
{
    /// <summary>
    /// A user-defined game entry. It behaves like a certified <see cref="SupportedGame"/>
    /// for per-game tuning, exclusions, Apex profiles and executable detection, but is
    /// matched only by its configured absolute executable path.
    /// </summary>
    public sealed class CustomGame
    {
        public string Title { get; set; }
        public string Normalized { get; set; }
        public string Executable { get; set; }
        public string CreatedUtc { get; set; }
        // True once the automatic/manual learned-executable entry for this
        // custom game has been created. One-time seeding for custom games that
        // existed before the learned-file seeding feature avoids recreating a
        // binding the user intentionally deleted from Learned executables.
        public bool LearnedBindingSeeded { get; set; }

        public CustomGame()
        {
            Title = string.Empty;
            Normalized = string.Empty;
            Executable = string.Empty;
            CreatedUtc = string.Empty;
        }

        public CustomGame Clone()
        {
            return new CustomGame
            {
                Title = Title ?? string.Empty,
                Normalized = Normalized ?? string.Empty,
                Executable = Executable ?? string.Empty,
                CreatedUtc = CreatedUtc ?? string.Empty,
                LearnedBindingSeeded = LearnedBindingSeeded
            };
        }

        public SupportedGame ToSupportedGame()
        {
            return new SupportedGame
            {
                Title = Title ?? string.Empty,
                Normalized = Normalized ?? string.Empty,
                Profile = "standard",
                IsCustom = true,
                CustomExecutable = Executable ?? string.Empty,
                Executables = new string[0],
                IconUrl = string.Empty
            };
        }
    }
}
