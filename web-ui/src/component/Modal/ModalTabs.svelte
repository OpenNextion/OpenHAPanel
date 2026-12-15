<script lang="ts">
    interface Props {
        value: string;
        options: { value: string; label: string }[];
        ariaLabel: string;
        placement?: 'full-row' | 'editor';
        onchange: (value: string) => void;
    }

    let { value, options, ariaLabel, placement = 'editor', onchange }: Props = $props();

    function handleKeydown(event: KeyboardEvent, index: number) {
        let nextIndex: number;
        if (event.key === 'ArrowRight') nextIndex = (index + 1) % options.length;
        else if (event.key === 'ArrowLeft') nextIndex = (index - 1 + options.length) % options.length;
        else if (event.key === 'Home') nextIndex = 0;
        else if (event.key === 'End') nextIndex = options.length - 1;
        else return;

        event.preventDefault();
        const tab = event.currentTarget as HTMLButtonElement;
        tab.parentElement?.querySelectorAll<HTMLButtonElement>('[role="tab"]')[nextIndex]?.focus();
        onchange(options[nextIndex].value);
    }
</script>

<div class="modal-tabs" class:full-row={placement === 'full-row'} role="tablist" aria-label={ariaLabel}>
    {#each options as option, index (option.value)}
        <button
            class:active={value === option.value}
            type="button"
            role="tab"
            aria-selected={value === option.value}
            tabindex={value === option.value ? 0 : -1}
            onclick={() => onchange(option.value)}
            onkeydown={(event) => handleKeydown(event, index)}
        >{option.label}</button>
    {/each}
</div>

<style lang="scss">
    .modal-tabs {
        display:flex;
        width:100%;
        min-width:0;
        flex:0 0 auto;
        border-bottom:2px solid var(--bs-border-color);
    }
    button {
        min-width:0;
        margin-bottom:-2px;
        padding: 0.75rem 1rem;
        flex:1 1 0;
        border:0;
        border-bottom:2px solid transparent;
        background:transparent;
        color:var(--body-text-color-grey, var(--bs-secondary-color));
        font:inherit;
        font-size:0.875rem;
        font-weight:500;
        text-align:center;
        cursor:pointer;
    }
    .modal-tabs.full-row button { padding-top:0.25rem; }
    button.active { border-bottom-color:var(--primary-button-bg); color:var(--primary-button-bg); }
    button:focus-visible { outline:2px solid var(--primary-button-bg); outline-offset:-4px; }
</style>
