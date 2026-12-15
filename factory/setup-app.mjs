#!/usr/bin/env node
// Creates the factory's GitHub App from a manifest, then stores its id, bot login and private key
// as repo variables/secrets with gh. You click "Create GitHub App" and "Install" in the browser;
// everything else is automatic. The private key goes straight to `gh secret set` on stdin and is
// never written to disk.
//
//   node factory/setup-app.mjs [--repo owner/name] [--name skid-patrol-factory]
//
// Needs: gh logged in as an admin of the repo (and an owner of the org, to create an org app).

import { createServer } from 'node:http';
import { randomBytes } from 'node:crypto';
import { execFileSync, spawn } from 'node:child_process';

const argv = process.argv.slice(2);
const opt = (k, d) => { const i = argv.indexOf(`--${k}`); return i >= 0 ? argv[i + 1] : d; };
const repo = opt('repo', process.env.GITHUB_REPOSITORY || 'SandboxServers/skid-patrol-2219');
const appName = opt('name', 'skid-patrol-factory');
const [owner] = repo.split('/');

const gh = (args, input) => execFileSync('gh', args, { input, encoding: 'utf8', stdio: [input ? 'pipe' : 'ignore', 'pipe', 'inherit'] }).trim();
const ownerType = JSON.parse(gh(['api', `users/${owner}`])).type;
const state = randomBytes(16).toString('hex');

const server = createServer(async (req, res) => {
  const url = new URL(req.url, 'http://127.0.0.1');
  const port = server.address().port;
  if (url.pathname === '/') {
    // Least privilege: what factory/cli.mjs apply and push need, nothing more. No webhook:
    // GitHub Actions is the event bus.
    const manifest = {
      name: appName,
      url: `https://github.com/${repo}`,
      description: 'Skid Patrol 2219 factory bot: applies agent results (comments, labels, PRs, statuses) and pushes factory/* branches.',
      public: false,
      redirect_url: `http://127.0.0.1:${port}/callback`,
      hook_attributes: { url: `https://github.com/${repo}`, active: false },
      default_permissions: { contents: 'write', workflows: 'write', issues: 'write', pull_requests: 'write', statuses: 'write', metadata: 'read' },
      default_events: [],
    };
    const action = ownerType === 'Organization'
      ? `https://github.com/organizations/${owner}/settings/apps/new?state=${state}`
      : `https://github.com/settings/apps/new?state=${state}`;
    const esc = (s) => s.replace(/&/g, '&amp;').replace(/"/g, '&quot;').replace(/</g, '&lt;');
    res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
    res.end(`<!doctype html><title>Create the factory app</title>
<form id="f" method="post" action="${esc(action)}"><input type="hidden" name="manifest" value="${esc(JSON.stringify(manifest))}">
<p>Sending you to GitHub to create <b>${esc(appName)}</b>...</p><button>Continue</button></form>
<script>document.getElementById('f').submit()</script>`);
    return;
  }
  if (url.pathname === '/callback') {
    if (url.searchParams.get('state') !== state) { res.writeHead(400); res.end('State mismatch; start again.'); return; }
    try {
      const code = url.searchParams.get('code');
      if (!/^[\w-]+$/.test(code ?? '')) throw new Error('missing code');
      const r = await fetch(`https://api.github.com/app-manifests/${code}/conversions`, {
        method: 'POST', headers: { accept: 'application/vnd.github+json', 'user-agent': 'skid-factory-setup' },
      });
      if (!r.ok) throw new Error(`conversion failed: ${r.status} ${await r.text()}`);
      const app = await r.json();
      gh(['variable', 'set', 'FACTORY_APP_ID', '--repo', repo, '--body', String(app.id)]);
      gh(['variable', 'set', 'FACTORY_BOT_LOGIN', '--repo', repo, '--body', `${app.slug}[bot]`]);
      gh(['secret', 'set', 'FACTORY_APP_PRIVATE_KEY', '--repo', repo], app.pem);
      const install = `${app.html_url}/installations/new`;
      res.writeHead(302, { location: install });
      res.end();
      console.log(`Created app ${app.slug} (id ${app.id}).`);
      console.log(`Set FACTORY_APP_ID, FACTORY_BOT_LOGIN=${app.slug}[bot] and secret FACTORY_APP_PRIVATE_KEY on ${repo}.`);
      console.log(`Now install it on ${repo} only: ${install}`);
    } catch (e) {
      res.writeHead(500); res.end(String(e.message));
      console.error(e.message);
      process.exitCode = 1;
    }
    setTimeout(() => server.close(), 500);
    return;
  }
  res.writeHead(404); res.end();
});

server.listen(0, '127.0.0.1', () => {
  const local = `http://127.0.0.1:${server.address().port}/`;
  console.log(`Opening ${local} (creates "${appName}" under ${owner}). Waiting for GitHub...`);
  const opener = process.platform === 'win32' ? ['cmd', ['/c', 'start', '', local]] : process.platform === 'darwin' ? ['open', [local]] : ['xdg-open', [local]];
  spawn(opener[0], opener[1], { stdio: 'ignore', detached: true }).unref();
});
