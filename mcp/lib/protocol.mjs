// The Model Context Protocol: JSON-RPC 2.0 messages in, answers out. The transports (stdio in
// server.mjs, HTTP in editor-link.mjs) only carry the messages.

const VERSIONS = ['2025-11-25', '2025-06-18', '2025-03-26', '2024-11-05'];

const PARSE_ERROR = -32700;
const INVALID_REQUEST = -32600;
const METHOD_NOT_FOUND = -32601;
const INVALID_PARAMS = -32602;
const INTERNAL_ERROR = -32603;
const RESOURCE_NOT_FOUND = -32002;

class ProtocolError extends Error {
  constructor(code, message) {
    super(message);
    this.code = code;
  }
}

// `tools`: { list, call(name, arguments) };
// `resources`: [{ uri, name, description, mimeType, read() }];
// `prompts`: [{ name, description, arguments, build(arguments) }], build returns the text.
export function createProtocol({ version, instructions, tools, resources, prompts }) {
  const methods = {
    initialize: ({ protocolVersion }) => ({
      protocolVersion: VERSIONS.includes(protocolVersion) ? protocolVersion : VERSIONS[0],
      capabilities: { tools: {}, resources: {}, prompts: {} },
      serverInfo: { name: 'particles', title: 'Particles', version },
      instructions,
    }),
    ping: () => ({}),
    'tools/list': () => ({ tools: tools.list }),
    'tools/call': async ({ name, arguments: parameters }) => {
      const result = await tools.call(name, parameters ?? {});
      if (!result) throw new ProtocolError(INVALID_PARAMS, `Unknown tool: ${name}`);
      return result;
    },
    'resources/list': () => ({ resources: resources.map(({ read, ...description }) => description) }),
    'resources/templates/list': () => ({ resourceTemplates: [] }),
    'resources/read': ({ uri }) => {
      const resource = resources.find((item) => item.uri === uri);
      if (!resource) throw new ProtocolError(RESOURCE_NOT_FOUND, `Unknown resource: ${uri}`);
      return { contents: [{ uri, mimeType: resource.mimeType, text: resource.read() }] };
    },
    'prompts/list': () => ({ prompts: prompts.map(({ build, ...description }) => description) }),
    'prompts/get': ({ name, arguments: values }) => {
      const prompt = prompts.find((item) => item.name === name);
      if (!prompt) throw new ProtocolError(INVALID_PARAMS, `Unknown prompt: ${name}`);
      const text = prompt.build(values ?? {});
      return { description: prompt.description, messages: [{ role: 'user', content: { type: 'text', text } }] };
    },
  };

  async function handleOne(message) {
    const isMessage = typeof message === 'object' && message !== null && !Array.isArray(message);
    const { id, method, params } = isMessage ? message : {};
    const fail = (code, text) => ({ jsonrpc: '2.0', id: id ?? null, error: { code, message: text } });
    // An answer: we ask clients nothing, so there is nothing to do with it.
    if (isMessage && method === undefined && ('result' in message || 'error' in message)) return null;
    if (typeof method !== 'string') return fail(INVALID_REQUEST, 'Not a JSON-RPC 2.0 request');
    if (id === undefined) return null; // a notification
    if (!Object.hasOwn(methods, method)) return fail(METHOD_NOT_FOUND, `Unknown method: ${method}`);
    try {
      return { jsonrpc: '2.0', id, result: await methods[method](params ?? {}) };
    } catch (error) {
      return fail(error instanceof ProtocolError ? error.code : INTERNAL_ERROR, error.message);
    }
  }

  // Answers one message as text, or a batch of them; null when there is nothing to answer.
  return async function handle(text) {
    let message;
    try {
      message = JSON.parse(text);
    } catch {
      return { jsonrpc: '2.0', id: null, error: { code: PARSE_ERROR, message: 'Not valid JSON' } };
    }
    if (!Array.isArray(message)) return handleOne(message);
    const answers = (await Promise.all(message.map(handleOne))).filter(Boolean);
    return answers.length > 0 ? answers : null;
  };
}
