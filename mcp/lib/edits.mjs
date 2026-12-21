// The step-by-step changes of the edit_particle_system tool, applied to an effect as JSON. The
// result is checked as a whole afterwards (Effects.examine), so only references are checked here.

export const EDIT_ACTIONS = [
  'set_module',
  'add_module',
  'remove_module',
  'set_renderer',
  'set_emitter',
  'add_emitter',
  'remove_emitter',
  'rename',
];

function needObject(value, key) {
  if (typeof value !== 'object' || value === null || Array.isArray(value)) throw new Error(`"${key}" must be an object`);
  return value;
}

// null: back to the default, which is what a missing parameter means.
function change(target, changes) {
  for (const [key, value] of Object.entries(needObject(changes, 'set'))) {
    if (value === null) delete target[key];
    else target[key] = value;
  }
}

function findEmitter(effect, name) {
  const emitter = effect.emitters.find((item) => item.name === name);
  if (!emitter) {
    throw new Error(`there is no emitter "${name}". There are: ${effect.emitters.map((item) => item.name).join(', ')}`);
  }
  return emitter;
}

// "Gravity", or "Gravity#2" for the second one.
function findModule(emitter, reference) {
  const [type, number = '1'] = String(reference).split('#');
  const module = emitter.modules.filter((item) => item.type === type)[Number(number) - 1];
  if (!module) {
    const types = emitter.modules.map((item) => item.type).join(', ');
    throw new Error(`"${emitter.name}" has no module "${reference}". It has: ${types || 'none'}`);
  }
  return module;
}

export function applyEdit(effect, edit, engine) {
  const { action, set, add } = edit ?? {};
  switch (action) {
    case 'set_module': {
      const module = findModule(findEmitter(effect, edit.emitter), edit.module);
      if (set?.type !== undefined && set.type !== module.type) {
        throw new Error('a module cannot change its type: remove it and add another');
      }
      change(module, set);
      break;
    }
    case 'add_module': {
      const { modules } = findEmitter(effect, edit.emitter);
      modules.splice(edit.index ?? modules.length, 0, needObject(add, 'add'));
      break;
    }
    case 'remove_module': {
      const { modules, ...emitter } = findEmitter(effect, edit.emitter);
      modules.splice(modules.indexOf(findModule({ ...emitter, modules }, edit.module)), 1);
      break;
    }
    case 'set_renderer': {
      const { renderer } = findEmitter(effect, edit.emitter);
      const type = needObject(set, 'set').type ?? renderer.type;
      if (type !== renderer.type && engine.renderers.has(type)) {
        // Another type: the parameters it does not have go.
        const known = engine.renderers.get(type).parameters.map((parameter) => parameter.id);
        for (const key of Object.keys(renderer)) if (!known.includes(key)) delete renderer[key];
      }
      change(renderer, set);
      break;
    }
    case 'set_emitter': {
      const emitter = findEmitter(effect, edit.emitter);
      if (set && ('modules' in set || 'renderer' in set)) {
        throw new Error('change modules and the renderer with set_module, add_module and set_renderer');
      }
      change(emitter, set);
      break;
    }
    case 'add_emitter':
      effect.emitters.push(needObject(add, 'add'));
      break;
    case 'remove_emitter':
      effect.emitters.splice(effect.emitters.indexOf(findEmitter(effect, edit.emitter)), 1);
      break;
    case 'rename':
      if (typeof edit.newName !== 'string') throw new Error('"newName" is missing');
      effect.name = edit.newName;
      break;
    default:
      throw new Error(`unknown action; use one of: ${EDIT_ACTIONS.join(', ')}`);
  }
}
