namespace ApexSenseBridgeTray.Models
{
    internal sealed class AudioDeviceOption
    {
        public string Id { get; set; }
        public string Label { get; set; }

        public override string ToString()
        {
            return Label ?? Id ?? string.Empty;
        }
    }
}
