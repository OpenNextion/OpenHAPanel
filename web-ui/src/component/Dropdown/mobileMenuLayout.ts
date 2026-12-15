interface Rect { top: number; bottom: number; left: number; right: number }
interface Viewport { top: number; left: number; width: number; height: number }
interface MenuOptions { boundary?: string; trigger?: HTMLElement }

/** Fill the dialog body vertically, regardless of the trigger's scroll position. */
export function getMobileMenuBounds(trigger: Rect, boundary: Rect, viewport: Viewport) {
    const top = Math.max(boundary.top, viewport.top);
    const bottom = Math.min(boundary.bottom, viewport.top + viewport.height);
    const left = Math.max(trigger.left, boundary.left, viewport.left);
    const right = Math.min(trigger.right, boundary.right, viewport.left + viewport.width);
    return bottom > top && right > left ? { top, left, width: right - left, height: bottom - top } : undefined;
}

/** Opt-in mobile positioning; top-layer rendering preserves styles and escapes clipping. */
export function fillMobileMenu(menu: HTMLElement, initial: MenuOptions) {
    if (!initial.boundary || typeof menu.showPopover !== 'function') return;
    let options = initial;
    const media = window.matchMedia('(max-width: 43.75rem)');
    const viewport = window.visualViewport;
    const originalStyle = menu.getAttribute('style');
    let frame = 0;
    let active = false;

    function reset() {
        if (!active) return;
        if (menu.matches(':popover-open')) menu.hidePopover();
        menu.removeAttribute('popover');
        menu.removeAttribute('data-mobile-menu');
        if (originalStyle === null) menu.removeAttribute('style');
        else menu.setAttribute('style', originalStyle);
        active = false;
    }

    function updatePosition() {
        const boundary = options.boundary ? menu.closest<HTMLElement>(options.boundary) : null;
        if (!media.matches || !options.trigger || !boundary) { reset(); return; }
        if (!menu.isConnected) return;
        const bounds = getMobileMenuBounds(options.trigger.getBoundingClientRect(), boundary.getBoundingClientRect(), {
            top: viewport?.offsetTop ?? 0, left: viewport?.offsetLeft ?? 0,
            width: viewport?.width ?? window.innerWidth, height: viewport?.height ?? window.innerHeight,
        });
        if (!bounds) { reset(); return; }
        menu.style.position = 'fixed';
        menu.style.inset = 'auto';
        menu.style.top = `${bounds.top}px`;
        menu.style.left = `${bounds.left}px`;
        // Bootstrap's w-100 uses !important; the mobile panel needs measured width.
        menu.style.setProperty('width', `${bounds.width}px`, 'important');
        menu.style.maxWidth = `${bounds.width}px`;
        menu.style.height = `${bounds.height}px`;
        menu.style.maxHeight = `${bounds.height}px`;
        menu.style.margin = '0';
        menu.style.boxSizing = 'border-box';
        if (!active) {
            menu.setAttribute('popover', 'manual');
            menu.setAttribute('data-mobile-menu', '');
            menu.showPopover();
            active = true;
        }
    }

    function schedule() {
        if (frame) return;
        frame = requestAnimationFrame(() => { frame = 0; updatePosition(); });
    }
    function onScroll(event: Event) {
        // Scrolling results should not reposition the panel or its sticky search field.
        if (event.target instanceof Node && menu.contains(event.target)) return;
        schedule();
    }

    const observer = new ResizeObserver(schedule);
    function observe() {
        observer.disconnect();
        if (options.trigger) observer.observe(options.trigger);
        const boundary = options.boundary ? menu.closest(options.boundary) : null;
        if (boundary) observer.observe(boundary);
    }
    observe();
    media.addEventListener('change', schedule);
    window.addEventListener('resize', schedule);
    document.addEventListener('scroll', onScroll, true);
    viewport?.addEventListener('resize', schedule);
    viewport?.addEventListener('scroll', schedule);
    updatePosition();
    schedule();

    return {
        update(next: MenuOptions) { options = next; observe(); schedule(); },
        destroy() {
            cancelAnimationFrame(frame);
            observer.disconnect();
            media.removeEventListener('change', schedule);
            window.removeEventListener('resize', schedule);
            document.removeEventListener('scroll', onScroll, true);
            viewport?.removeEventListener('resize', schedule);
            viewport?.removeEventListener('scroll', schedule);
            reset();
        },
    };
}
