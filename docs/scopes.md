# Permissions Slantcut asks for

Slantcut asks Atlassian only for what the app can do today. A permission is added in the same change as the feature that needs it, and this list is updated with it. When the list grows, everyone has to approve the app again.

Slantcut always acts as the person who signed in. A permission here never lets someone do more in Jira than they already can.

| Scope | Name in the Atlassian developer console | Why Slantcut needs it |
|---|---|---|
| `offline_access` | None, it is not in the console | Staying signed in after the first hour |
| `read:jira-user` | View user profiles (classic) | Showing your name and telling accounts apart |
| `read:jira-work` | View Jira issue data (classic) | Lists, search, tickets, comments, spaces, filters and statuses |
| `write:jira-work` | Create and manage issues (classic) | Saving a comment you edited |
| `read:board-scope:jira-software` | View boards, backlogs, and related items (granular) | Finding a board and its tickets |
| `read:board-scope.admin:jira-software` | View board configuration (granular) | The columns of a board |
| `read:sprint:jira-software` | View sprints (granular) | The running sprint and its tickets |
| `read:project:jira` | View projects (granular) | Atlassian requires it for the list of boards and their columns |
| `read:issue-details:jira` | View issue details (granular) | Atlassian requires it for the tickets of a board |
| `read:jql:jira` | View JQL (granular) | Atlassian requires it for the tickets of a sprint |

Classic and granular scopes are mixed because the board and sprint requests have no classic ones.

The list in the code is `SignIn::scopes()` in `app/api/sign_in.cpp`. Atlassian refuses a sign-in that asks for a scope the console does not have, so change the console first.

## What is saved, and where

- The sign-in is kept in the password store of the system: the Keychain on macOS, Credential Manager on Windows, and GNOME Keyring or KWallet on Linux. If Linux has none, the sign-in ends when the app closes.
- The sign-in server in `server/` adds the secret of the app to a request and passes it to Atlassian. It saves nothing and logs nothing.
- Signing out removes the sign-in, saved tickets and stars from this computer.
- To end the access from Atlassian's side, remove Slantcut under Connected apps in the settings of your Atlassian account.
