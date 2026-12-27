using Microsoft.UI.Xaml;

namespace Tabletop;

public partial class App : Application
{
    private MainWindow? window;

    public App()
    {
        InitializeComponent();
        UnhandledException += (_, args) => Program.Report(args.Exception);
    }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        window = new MainWindow();
        window.Activate();
        if (Environment.GetCommandLineArgs().Contains("--smoke-test"))
            window.DispatcherQueue.TryEnqueue(async () =>
            {
                try { await window.SmokeTest(); Environment.Exit(0); }
                catch (Exception error) { Program.Report(error); }
            });
    }
}
