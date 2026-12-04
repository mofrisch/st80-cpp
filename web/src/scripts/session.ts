const sessionKey = 'st80.workspace.session';

let sessionId: string | undefined;

export function getSessionId(): string {
  if (sessionId !== undefined) {
    return sessionId;
  }

  sessionId = crypto.randomUUID();
  try {
    sessionId = sessionStorage.getItem(sessionKey) ?? sessionId;
    sessionStorage.setItem(sessionKey, sessionId);
  } catch {
    // Both tools can still use their current session when storage is disabled.
  }
  return sessionId;
}
