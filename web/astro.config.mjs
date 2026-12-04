import { defineConfig } from 'astro/config';
import { createWorkspaceBridge } from './server/workspace.mjs';

function installWorkspaceBridge(server) {
  const { middleware, close } = createWorkspaceBridge();
  server.middlewares.use(middleware);
  server.httpServer?.once('close', close);
}

export default defineConfig({
  server: { host: '127.0.0.1' },
  devToolbar: { enabled: false },
  vite: {
    plugins: [{
      name: 'st80-workspace',
      configureServer: installWorkspaceBridge,
      configurePreviewServer: installWorkspaceBridge,
    }],
  },
});
