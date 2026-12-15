import { tick } from 'svelte';

function toHashRoute(location: string) {
    if (!location || (location[0] !== '/' && !location.startsWith('#/'))) throw new Error(`Invalid SPA route: ${location}`);
    return location.startsWith('#') ? location : `#${location}`;
}

function notifyHashChange(oldURL: string, newURL: string) {
    try {
        window.dispatchEvent(new HashChangeEvent('hashchange', { oldURL, newURL }));
    } catch {
        window.dispatchEvent(new Event('hashchange'));
    }
}

/** Keep Safari navigation client-side when the page is served by ESP32. */
export async function push(location: string) {
    const destination = toHashRoute(location);
    await tick();
    if (window.location.hash === destination) return;

    const oldURL = window.location.href;
    window.history.replaceState({
        ...window.history.state,
        __svelte_spa_router_scrollX: window.scrollX,
        __svelte_spa_router_scrollY: window.scrollY,
    }, '');
    window.history.pushState({}, '', destination);
    notifyHashChange(oldURL, window.location.href);
}

interface ILinkOptions {
    href?: string;
    disabled?: boolean;
}

function normalizeOptions(value?: string | ILinkOptions): ILinkOptions {
    return typeof value === 'string' ? { href: value } : (value ?? {});
}

function updateHref(node: HTMLAnchorElement, options: ILinkOptions) {
    const href = options.href || node.getAttribute('href');
    if (!href) throw new Error('SPA link requires an href');
    node.setAttribute('href', toHashRoute(href));
}

export function link(node: HTMLAnchorElement, value?: string | ILinkOptions) {
    let options = normalizeOptions(value);
    updateHref(node, options);

    const handleClick = (event: MouseEvent) => {
        if (
            event.defaultPrevented || event.button !== 0 || event.metaKey || event.ctrlKey ||
            event.shiftKey || event.altKey || node.target === '_blank'
        ) return;

        event.preventDefault();
        if (!options.disabled) void push(node.getAttribute('href')!);
    };

    node.addEventListener('click', handleClick);
    return {
        update(nextValue?: string | ILinkOptions) {
            options = normalizeOptions(nextValue);
            updateHref(node, options);
        },
        destroy() {
            node.removeEventListener('click', handleClick);
        },
    };
}
