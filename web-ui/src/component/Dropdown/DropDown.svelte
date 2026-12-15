<script lang="ts">
    import { _ } from 'svelte-i18n';
    import { flushSync, tick, type Snippet } from 'svelte';
    import SvgIcon from '../Icon/SvgIcon.svelte';
    import { fillMobileMenu } from './mobileMenuLayout';

    interface Option {
        label: string
        value: any
        disabled?: boolean
    }

    interface DropDownProps {
        value: any
        options: Option[]
        disabled: boolean
        children: Snippet
        optionSnippet: Snippet<[option: Option, active: boolean]>
        onchange: (value: any, previousValue?: any) => void
        id: string
        ariaLabel: string
        searchable: boolean
        searchInMenu: boolean
        searchValue: string
        searchPlaceholder: string
        noOptionsText: string
        onsearch: (value: string) => void
        placement: 'top' | 'bottom'
        showSearchInput: boolean
        keyboardNavigation: boolean
        mobileMenuBoundary: string
    }

    let {
        value = $bindable(),
        options = [],
        disabled = false,
        children,
        optionSnippet,
        onchange,
        id,
        ariaLabel,
        searchable = false,
        searchInMenu = false,
        searchValue = $bindable(''),
        searchPlaceholder = '',
        noOptionsText = '',
        onsearch,
        placement = 'bottom',
        showSearchInput = true,
        keyboardNavigation = false,
        mobileMenuBoundary,
    }: Partial<DropDownProps> = $props();

    let selectedLabel = $derived.by(() => options.find(option => option.value === value)?.label ?? value);
    let expanded = $state(false);
    let menuElement = $state<HTMLUListElement>();
    let searchInput = $state<HTMLInputElement>();
    let triggerElement = $state<HTMLButtonElement>();

    $effect(() => {
        if (!expanded) return;
        void tick().then(() => {
            if (searchInput) searchInput.focus({ preventScroll: Boolean(menuElement?.hasAttribute('data-mobile-menu')) });
            else if (keyboardNavigation) {
                const options = navigableOptions();
                (options.find((option) => option.classList.contains('active')) ?? options[0] ?? menuElement)?.focus();
            }
            menuElement?.querySelector<HTMLElement>('.dropdown-item.active')?.scrollIntoView({ block: 'nearest' });
        });
    });

    function openSearch() {
        if (disabled) return;
        expanded = true;
    }

    function updateSearch(value: string) {
        searchValue = value;
        expanded = true;
        onsearch?.(value);
    }

    function navigableOptions() {
        return Array.from(menuElement?.querySelectorAll<HTMLElement>('.dropdown-item:not(.disabled)') ?? []);
    }

    function handleMenuKeydown(event: KeyboardEvent) {
        if (!keyboardNavigation) return;
        if (event.key === 'Escape' || event.key === 'Tab') {
            if (event.key === 'Escape') event.preventDefault();
            flushSync(() => { expanded = false; });
            triggerElement?.focus();
            return;
        }
        const inputTarget = (event.target as HTMLElement)?.tagName === 'INPUT';
        if (inputTarget && !['ArrowDown', 'ArrowUp', 'Enter'].includes(event.key)) return;
        const options = navigableOptions();
        if (!options.length) return;
        const index = options.findIndex((option) => option === menuElement?.ownerDocument.activeElement);
        let nextIndex: number;
        if (event.key === 'ArrowDown') nextIndex = index < 0 ? 0 : (index + 1) % options.length;
        else if (event.key === 'ArrowUp') nextIndex = index < 0 ? options.length - 1 : (index - 1 + options.length) % options.length;
        else if (event.key === 'Home') nextIndex = 0;
        else if (event.key === 'End') nextIndex = options.length - 1;
        else if (event.key === 'Enter' || event.key === ' ') {
            event.preventDefault();
            options[index < 0 ? 0 : index].click();
            return;
        } else return;
        event.preventDefault();
        options[nextIndex].focus();
        options[nextIndex].scrollIntoView({ block: 'nearest' });
    }

    const handleSelected = (event: Event, _value: any, optionDisabled = false) => {
        event.preventDefault();
        event.stopPropagation();
        if (disabled || optionDisabled) return;
        const prevValue = value;
        expanded = false;
        if (keyboardNavigation) triggerElement?.focus();
        if (prevValue === _value) return;
        value = _value;
        onchange?.(_value, prevValue);
    };
</script>

<div class="dropdown" class:disabled class:opens-up={placement === 'top'} class:search-in-menu={searchable && searchInMenu && !!children}>
    {#if searchable}
        {#if children && (searchInMenu || !expanded)}
            <button
                bind:this={triggerElement}
                {id}
                class="dropdown-trigger custom-searchable-trigger"
                type="button"
                aria-expanded={expanded}
                aria-label={ariaLabel}
                aria-haspopup={keyboardNavigation ? 'listbox' : undefined}
                aria-controls={keyboardNavigation && id ? `${id}-menu` : undefined}
                {disabled}
                onclick={searchInMenu ? () => (expanded = !expanded) : openSearch}
                onkeydown={(event) => {
                    if (keyboardNavigation && ['ArrowDown', 'ArrowUp'].includes(event.key)) {
                        event.preventDefault();
                        expanded = true;
                    }
                }}
            >
                {@render children()}
            </button>
        {:else}
            <div class="dropdown-trigger searchable-trigger" role="combobox" aria-expanded={expanded} aria-label={ariaLabel} aria-controls={id ? `${id}-menu` : undefined}>
                <SvgIcon name="mdi:magnify" />
                <input
                    bind:this={searchInput}
                    {id}
                    value={searchValue}
                    placeholder={searchPlaceholder || String(selectedLabel ?? '')}
                    {disabled}
                    onfocus={openSearch}
                    oninput={(event) => updateSearch(event.currentTarget.value)}
                    onkeydown={(event) => {
                        if (event.key === 'Escape') expanded = false;
                    }}
                />
                {#if searchValue}
                    <button
                        type="button"
                        class="searchable-clear"
                        aria-label={$_('common.clearSearch')}
                        onclick={(event) => {
                            event.stopPropagation();
                            updateSearch('');
                            void tick().then(() => searchInput?.focus());
                        }}
                    >
                        <SvgIcon name="mdi:close" />
                    </button>
                {/if}
                <button type="button" class="searchable-arrow arrow" aria-label={ariaLabel} {disabled} onclick={() => (expanded = !expanded)}>
                    <SvgIcon name="mdi:menu-down" />
                </button>
            </div>
        {/if}
    {:else if children}
        <button
            {id}
            class="h-100 w-100 d-flex align-items-center justify-content-center dropdown-toggle dropdown-trigger"
            type="button"
            aria-expanded={expanded}
            aria-label={ariaLabel}
            {disabled}
            onclick={() => (expanded = !expanded)}
        >
            <div class="h-100 d-flex align-items-center flex-grow-1 label-content">
                {@render children()}
            </div>
            <div class="h-100 d-flex align-items-center justify-content-center arrow">
                <i class="d-flex">
                    <SvgIcon name="mdi:menu-down" />
                </i>
            </div>
        </button>
    {:else}
        <button
            class="btn btn-secondary dropdown-toggle"
            type="button"
            aria-expanded={expanded}
            aria-label={ariaLabel}
            {disabled}
            onclick={() => (expanded = !expanded)}
        >
            { selectedLabel }
            <span class="arrow" aria-hidden="true"><SvgIcon name="mdi:menu-down" /></span>
        </button>
    {/if}
    {#if expanded}
        <button
            class="dropdown-shadow"
            type="button"
            tabindex={keyboardNavigation ? -1 : undefined}
            aria-label={$_('common.closeDropdown')}
            onclick={(event) => {
                event.preventDefault();
                event.stopPropagation();
                expanded = false;
            }}
        ></button>
        <ul bind:this={menuElement} use:fillMobileMenu={{ boundary: mobileMenuBoundary, trigger: triggerElement }} id={id ? `${id}-menu` : undefined} class="show w-100 dropdown-menu" role={keyboardNavigation ? 'listbox' : undefined} aria-label={keyboardNavigation ? ariaLabel : undefined} tabindex="-1" onkeydown={handleMenuKeydown}>
            {#if searchable && searchInMenu && showSearchInput}
                <li class="dropdown-search" role="none">
                    <div class="dropdown-search-field">
                        <SvgIcon name="mdi:magnify" />
                        <input
                            bind:this={searchInput}
                            value={searchValue}
                            placeholder={searchPlaceholder || String(selectedLabel ?? '')}
                            {disabled}
                            aria-label={ariaLabel}
                            oninput={(event) => updateSearch(event.currentTarget.value)}
                            onkeydown={(event) => {
                                if (event.key === 'Escape') expanded = false;
                            }}
                        />
                        {#if searchValue}
                            <button
                                type="button"
                                class="searchable-clear"
                                aria-label={$_('common.clearSearch')}
                                onclick={(event) => {
                                    event.stopPropagation();
                                    updateSearch('');
                                    void tick().then(() => searchInput?.focus());
                                }}
                            >
                                <SvgIcon name="mdi:close" />
                            </button>
                        {/if}
                    </div>
                </li>
            {/if}
            {#each options as option, index (`${option.label}-${index}`)}
                <li class="dropdown-item" class:active={option.value === value} class:disabled={option.disabled} onclick={(event) => handleSelected(event, option.value, option.disabled)} data-value={option.value} role={keyboardNavigation ? 'option' : 'none'} aria-selected={keyboardNavigation ? option.value === value : undefined} aria-disabled={option.disabled || undefined} tabindex="-1">
                    {#if optionSnippet}
                        {@render optionSnippet(option, option.value === value)}
                    {:else}
                        { option.label }
                    {/if}
                </li>
            {:else}
                {#if noOptionsText}<li class="dropdown-empty" role="status">{noOptionsText}</li>{/if}
            {/each}
        </ul>
    {/if}
</div>

<style lang="scss">
.dropdown {
    width: 10rem;
    cursor: pointer;
    &.disabled {
        cursor: default;
        opacity: 0.7;
    }
    &.search-in-menu {
        position: relative;
    }
    .dropdown-trigger {
        padding: 0;
        color: inherit;
        border: 0;
        background: transparent;
        text-align: left;
    }
    .searchable-trigger {
        display: flex;
        min-height: 40px;
        padding: 0 0.65rem;
        align-items: center;
        gap: 0.5rem;
        background: transparent;
    }
    .custom-searchable-trigger {
        width: 100%;
        min-height: 56px;
    }
    .searchable-trigger input {
        min-width: 0;
        flex: 1;
        border: 0;
        outline: 0;
        background: transparent;
        color: inherit;
    }
    .searchable-arrow,
    .searchable-clear {
        display: inline-flex;
        padding: 0;
        border: 0;
        background: transparent;
        color: var(--body-text-color-grey);
    }
    .searchable-clear {
        flex: 0 0 auto;
        font-size: 1rem;
    }
    .searchable-arrow {
        color: var(--secondary-text-color, var(--body-text-color-grey, var(--bs-secondary-color)));
    }
    .searchable-arrow :global(.sf-icon) {
        font-size: 1.25rem;
        transition: transform 0.25s;
        transform: rotate(0deg);
    }
    .searchable-trigger[aria-expanded="true"] .searchable-arrow :global(.sf-icon) {
        transform: rotate(180deg);
    }
    .dropdown-toggle {
        &::after {
            display: none;
        }
        .arrow {
            :global {
                .sf-icon {
                    font-size: 1.25rem;
                    transition: transform 0.25s;
                    transform: rotate(0deg);
                }
            }
        }
        &[aria-expanded="true"] {
            .arrow {
                :global {
                    .sf-icon {
                        transform: rotate(180deg);
                    }
                }
            }
        }
        .label-content {
            width: calc(100% - 1rem);
        }
        .arrow {
            display: inline-flex;
            width: 1rem;
            flex: 0 0 auto;
            align-items: center;
            justify-content: center;
            vertical-align: middle;
            color: var(--secondary-text-color, var(--body-text-color-grey, var(--bs-secondary-color)));
        }
    }
    .dropdown-shadow {
        position: fixed;
        inset: 0;
        z-index: 999;
        padding: 0;
        border: 0;
        background: transparent;
        cursor: auto;
    }
    .dropdown-menu {
        --bs-dropdown-link-active-color: var(--body-text-color-highlight);
        z-index: 1000;
    }
    &.search-in-menu .dropdown-menu {
        position: absolute;
        top: 100%;
        left: 0;
        max-height: 19.5rem;
        padding: 0;
        margin-top: 0;
        overflow: auto;
        overscroll-behavior: contain;
    }
    &.search-in-menu.opens-up .dropdown-menu {
        top: auto;
        bottom: 100%;
        margin-bottom: 0;
    }
    .dropdown-search {
        position: sticky;
        top: 0;
        z-index: 1;
        padding: 0.5rem 0.75rem 0.625rem;
        background: var(--body-inner-level-2);
        list-style: none;
    }
    .dropdown-search-field {
        display: flex;
        min-height: 2.5rem;
        padding: 0 0.625rem;
        align-items: center;
        gap: 0.5rem;
        border: 0.0625rem solid var(--bs-border-color);
        border-radius: 0.625rem;
    }
    .dropdown-search-field:focus-within {
        border-color: var(--dropdown-focus-color, var(--primary-button-bg));
    }
    .dropdown-search-field > :global(.sf-icon) {
        flex: 0 0 auto;
        font-size: 1.25rem;
    }
    .dropdown-search-field input {
        min-width: 0;
        padding: 0;
        flex: 1;
        border: 0;
        outline: 0;
        background: transparent;
        color: inherit;
        font: inherit;
    }
    .dropdown-search-field .searchable-clear {
        display: inline-flex;
        flex: 0 0 auto;
        align-items: center;
    }
    .dropdown-empty {
        padding: 0.75rem;
        color: var(--bs-secondary-color);
        cursor: default;
        text-align: center;
    }
}
</style>
