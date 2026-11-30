# PulsarUI protocol (v1)

PulsarUI is a normal process. The host app starts it, writes one JSON object per
line to stdin and reads one JSON object per line from stdout. Logs go to stderr.

```
app ── render / appearance / quit ──▶ pulsar-ui
app ◀── ready / event / closed / warning ── pulsar-ui
```

All messages are UTF-8 JSON. Unknown fields are ignored. Unknown node types
produce a `warning` and render nothing, so a newer client can degrade safely.

## Events from the runtime

| `type` | Payload | Meaning |
| --- | --- | --- |
| `ready` | `protocol`, `runtime` | Runtime is up; send the first `render`. |
| `event` | `id`, `action`, `value` | A widget with that id changed. |
| `closed` | — | The user closed the window. Exit or re-open. |
| `warning` | `message` | A node could not be built. |

`action` is one of `click`, `change`, `submit` or `select`. `value` is a JSON
value: booleans for toggles/checkboxes, numbers for sliders, strings for text,
pickers, sidebar selections and navigation links.

## Commands to the runtime

```json
{"type":"render","window":{"title":"Notes","width":720,"height":480},
 "toolbar":{"type":"label","text":"Notes"},
 "body":{"type":"vstack","spacing":12,"padding":[20,24],"children":[]}}
```

`render` replaces the whole window. `window` is optional after the first render;
`toolbar` and `body` accept any node. Use `{"type":"appearance","value":"dark"}`,
`"light"` or `"system"` to follow the app preference. `{"type":"quit"}` closes.

## Common style fields

Every node accepts:

| Field | Type | Meaning |
| --- | --- | --- |
| `id` | string | Event identifier, where the node emits events. |
| `padding` | number or `[v,h]` or `[t,r,b,l]` | Inner padding. |
| `width`, `height` | number | Fixed size. |
| `minWidth`, `minHeight`, `maxWidth`, `maxHeight` | number | Size limits. |
| `fillWidth`, `fillHeight` | bool | Expand to the available space. |
| `flex` | number | Share of free space in a stack. |
| `hidden`, `disabled` | bool | |
| `opacity` | 0..1 | |
| `tooltip` | string | Hover help. |
| `background` | colour, `glass`, `glassClear`, `sidebar`, `none` | |
| `radius` | number | Corner radius. |

Colours are named (`accent`, `red`, `green`, `blue`, `orange`, `purple`,
`pink`, `teal`, `mint`, `yellow`, `brown`, `gray`, `label`, `secondary`,
`tertiary`, `destructive`, `onAccent`) or `#RRGGBB`.

## Containers

| `type` | Fields |
| --- | --- |
| `vstack`, `hstack`, `zstack`, `lazyvstack`, `lazyhstack` | `children`, `spacing`, `align` |
| `scroll`, `scrollview` | `children`, `spacing`, `axes`: `vertical` (default), `horizontal`, `both` |
| `grid`, `lazyvgrid` | `children`, `columns` (default 2), `spacing` |
| `list` | `rows`, `title`; each row is a node or `{title, subtitle, icon, value, id, chevron, noDivider}` |
| `form` | `children`, `spacing` (default 16) |
| `group` | `children`, `spacing` |
| `section` | `title`, `rows` (`{title, subtitle, control}`) |
| `card` | `children`, `spacing`, `inset`, `radius`, `material` (`glass` or `none`), `background` |
| `split`, `navigationsplitview` | `sidebar`, `detail`, `sidebarWidth`, `minSidebarWidth`, `maxSidebarWidth`, `glass` |
| `sidebar` | `items`, `selection`, `id`, `glass` (Liquid Glass material) |
| `tabs`, `tabview` | `tabs`: `[{title, content}]`, `selected`, `id` |
| `navigationstack`, `navigation` | `title`, `children`, `spacing`, `showBack`, `backId` (Liquid Glass back button) |

`sidebar` items are `{id, title, icon, subtitle, badge, header, disabled}`.
`header: true` renders a group caption. Selecting a row emits `select` with the
row id. `split` and `tabs` also accept `children` as a fallback.

## Controls

| `type` | Fields | Event |
| --- | --- | --- |
| `button` | `text`, `id`, `icon`, `role`: `default`, `prominent`, `borderless`, `destructive`, `glass`, `back`, `forward` | `click` |
| `backbutton` | `id` (default `"back"`), `text` (Liquid Glass back button with chevron) | `click` |
| `forwardbutton` | `id` (default `"forward"`), `text` (Liquid Glass forward button with chevron) | `click` |
| `navbuttons`, `navigationbuttons` | `backId`, `forwardId`, `canGoBack`, `canGoForward` (Liquid Glass nav capsule) | `click` |
| `toggle` | `label`, `value`, `id` | `change` bool |
| `checkbox` | `label`, `value`, `id` | `change` bool |
| `slider` | `value`, `min`, `max`, `step`, `id` | `change` number |
| `stepper` | `label`, `value`, `min`, `max`, `step`, `id` | `change` number |
| `disclosuregroup` | `label`, `expanded`, `children`, `id` | `change` bool |
| `textfield`, `searchfield` | `value`, `placeholder`, `secure`, `id` | `change` / `submit` string |
| `picker` | `options` (strings or `{label,value}`), `value`, `selected`, `style`: `segmented` or `menu`, `id` | `change` value |
| `menu` | `label`, `icon`, `borderless`, `items` | `click` item id |
| `navigationlink` | `text`/`title`, `icon`, `value`, `id` | `click` value |
| `progress`, `progressview` | `value` (omit for indeterminate), `style`: `bar` or `spinner` | — |
| `gauge` | `label`, `value` | — |
| `labeledcontent` | `label`, `content` | — |

Menu items: `{title, id, icon, disabled, checked, destructive, separator,
items}`. Nested `items` open as a submenu.

## Content

| `type` | Fields |
| --- | --- |
| `label`, `text` | `text`, `font` (`largeTitle`, `title1`, `title2`, `title3`, `headline`, `body`, `callout`, `subheadline`, `footnote`, `caption`), `weight` (`thin`, `light`, `regular`, `medium`, `semibold`, `bold`), `color`, `align`, `lines`, `icon`, `iconColor` |
| `icon` | `name` (SF-style name from the icon map), `size`, `color` |
| `image` | `path`, or `systemName` for a vector icon |
| `shape` | `shape`: `rectangle`, `rounded`, `capsule`, `circle`; `fill`, `stroke`, `strokeWidth`, `gradient`: `[top, bottom]` |
| `spacer` | `min` |
| `divider` | — |

## Example session

```
→ {"type":"render","window":{"title":"Hola","width":640,"height":420},
   "body":{"type":"vstack","padding":24,"children":[
     {"type":"label","text":"Hola","font":"largeTitle"},
     {"type":"button","id":"ok","text":"Continuar","role":"prominent"}]}}
← {"type":"ready","protocol":1,"runtime":"pulsar-ui"}
← {"type":"event","id":"ok","action":"click","value":null}
```

The runtime never blocks on rendering: while it waits for the next line the UI
stays interactive. A `render` is applied on the UI thread, so clients may send
it from any thread or language.
