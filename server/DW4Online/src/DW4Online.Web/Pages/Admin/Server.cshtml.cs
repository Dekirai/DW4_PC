using DW4Online.Domain.Abstractions;
using DW4Online.Domain.Services;
using DW4Online.Web.Auth;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.Mvc.RazorPages;

namespace DW4Online.Web.Pages.Admin;

/// <summary>
/// Admins: the planned stop (the restart warning of DW4Online 0.2.5). Announce a stop in 1-60 minutes: players online see
/// "Server restart in N s." in the game from 600 s on, every page shows a banner, new players can't enter during the last
/// minute; at the time the service stops and stays stopped until it is started again on the server (there is no restart
/// from here). An announcement can be replaced or cancelled; a stop the server runs already (Stop-Service) cannot. Both
/// actions are audited (server_stop_announced, server_stop_cancelled). POST-redirect-GET: a done action redirects to the
/// page with its result line (?done=announced or cancelled), so reloading the page to see the time left never sends the
/// form again; a refused action shows its error on the posted page.
/// </summary>
public sealed class ServerModel(ServerStopService stops) : PageModel
{
    [BindProperty] public int? Minutes { get; set; } = 5;

    public ServerStopView View { get; private set; } = new(null, 0);
    public string? Message { get; private set; }
    public string? Error { get; private set; }

    /// <summary>The page; after a done action (<paramref name="done"/>) its result line, as long as it still holds.</summary>
    public void OnGet(string? done)
    {
        Load();
        Message = done switch
        {
            "announced" when View.Stop is { Kind: ServerStopKind.Announced } stop => $"The server stops at {Format.Time(stop.AtUtc, seconds: true)}.",
            "cancelled" when View.Stop is null => "The stop was cancelled.",
            _ => null,
        };
    }

    public async Task<IActionResult> OnPostAnnounceAsync(CancellationToken ct)
    {
        var result = await stops.AnnounceAsync(HttpContext.WebSession()!.AccountId, Minutes, HttpContext.Caller().Ip, ct);
        if (result.Ok) return Redirect("~/admin/server?done=announced");
        Error = result.Error!.Message;
        Load();
        return Page();
    }

    public async Task<IActionResult> OnPostCancelAsync(CancellationToken ct)
    {
        var result = await stops.CancelAsync(HttpContext.WebSession()!.AccountId, HttpContext.Caller().Ip, ct);
        if (result.Ok) return Redirect("~/admin/server?done=cancelled");
        Error = result.Error!.Message;
        Load();
        return Page();
    }

    public bool Stopping => View.Stop?.Kind == ServerStopKind.Stopping;

    private void Load()
    {
        ModelState.Clear();
        View = stops.State();
    }
}
