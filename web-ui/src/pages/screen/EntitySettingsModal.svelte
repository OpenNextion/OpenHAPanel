<script lang="ts">
    import { _ } from 'svelte-i18n';
    import { cloneDeep } from 'lodash-es';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import Modal from '@/component/Modal/Modal.svelte';
    import ModalTabs from '@/component/Modal/ModalTabs.svelte';
    import StatisticsGraphEditor from './editors/StatisticsGraphEditor.svelte';
    import EnergyCardEditor from './editors/EnergyCardEditor.svelte';
    import TileCardEditor from './editors/TileCardEditor.svelte';
    import CardEditorPreview from './editors/CardEditorPreview.svelte';
    import { createCardEditorDraft, getCardEditorTitleKey, normalizeCardEditorDraft, validateCardEditorDraft } from './editors/cardEditorModel';
    import { toActionSelection } from './editors/tileEditorModel';
    import { getHassEntityDisplayName } from '@/hooks/useHassEntity';
    import { haRegistryStore } from '@/stores/haRegistry';
    import { removeScreenCardById, screenConfigStore, updateScreenCardById } from '@/stores/screenConfig';
    import { deleteScreenEntity, saveScreenEntitySettings, type TEntityPickerMode } from '@/hooks/useScreenConfiguration';
    import type { IHassScreenConfigCard } from '@/types/screenConfig';

    interface Props {
        visible: boolean;
        mode: TEntityPickerMode;
        screenIndex: number | null;
        entityId: string;
        onclose: () => void;
        initialCard?: IHassScreenConfigCard | null;
        oncreate?: (card: IHassScreenConfigCard) => void;
    }
    let { visible, mode, screenIndex, entityId, onclose, initialCard = null, oncreate }: Props = $props();
    let draft = $state<IHassScreenConfigCard | null>(null);
    let activeTab = $state<'config' | 'layout'>('config');
    let session = $state('');
    let initializedKey = '';
    const screen = $derived($screenConfigStore.screens.find((item) => item.index === screenIndex));
    const activeCard = $derived(mode === 'entity' ? initialCard ?? screen?.cards?.find((card) => card.id === entityId || card.data.entity === entityId) : undefined);
    const activeBadge = $derived(mode === 'badge' ? screen?.badges?.find((badge) => badge.data.entity === entityId) : undefined);
    const isCreate = $derived(Boolean(initialCard));
    // Preview and commit always consume this same normalized draft.
    const previewDraft = $derived(draft ? normalizeCardEditorDraft(draft, mode, $haRegistryStore) : null);
    const cardType = $derived(previewDraft?.type ?? activeCard?.type ?? 'tile');
    const dialogTitle = $derived($_(getCardEditorTitleKey(cardType, mode)));
    const layoutTabAvailable = $derived(mode === 'entity' && cardType === 'tile');
    const canSave = $derived(Boolean(screen && (isCreate || activeCard || activeBadge) && previewDraft && validateCardEditorDraft(previewDraft, mode, $haRegistryStore)));

    $effect(() => {
        if (!visible || screenIndex === null || (!entityId && !initialCard)) {
            initializedKey = ''; draft = null; return;
        }
        const key = `${mode}:${screenIndex}:${entityId}:${initialCard?.type ?? 'edit'}`;
        if (initializedKey === key) return;
        initializedKey = key;
        const source = mode === 'badge'
            ? { type: 'tile', data: activeBadge?.data ?? { entity: entityId } }
            : activeCard ?? { type: 'tile', data: { entity: entityId } };
        draft = createCardEditorDraft(source, mode, $haRegistryStore);
        activeTab = 'config'; session = key;
    });
    $effect(() => { if (!layoutTabAvailable && activeTab === 'layout') activeTab = 'config'; });

    function updateDraft(data: IHassScreenConfigCard['data']) {
        if (draft) draft = { ...draft, data };
    }
    function save() {
        if (!canSave || !previewDraft || screenIndex === null) return;
        const card = cloneDeep(previewDraft);
        if (isCreate) oncreate?.({ type: card.type, data: card.data });
        else if (mode === 'entity' && card.type !== 'tile') updateScreenCardById(screenIndex, activeCard?.id ?? entityId, { data: card.data });
        else {
            const data = card.data;
            const id = data.entity ?? '';
            saveScreenEntitySettings(mode, screenIndex, mode === 'badge' ? activeBadge?.data.entity ?? entityId : activeCard?.data.entity ?? entityId,
                id, getHassEntityDisplayName(id, $haRegistryStore), toActionSelection(data.actionConfig?.tap_action), toActionSelection(data.actionConfig?.hold_action), toActionSelection(data.actionConfig?.icon_tap_action),
                mode === 'entity' ? data.full_width : undefined, mode === 'entity' ? data.features : undefined, mode === 'entity' ? data.features_position : undefined);
        }
        onclose();
    }
    function remove() {
        if (screenIndex === null || !entityId) return;
        if (mode === 'entity' && activeCard && activeCard.type !== 'tile') removeScreenCardById(screenIndex, activeCard.id ?? entityId);
        else deleteScreenEntity(mode, screenIndex, mode === 'badge' ? activeBadge?.data.entity ?? entityId : activeCard?.data.entity ?? entityId);
        onclose();
    }
</script>

<Modal modalVisible={visible} footer={false} mobileSheet={true} setVisible={(nextVisible) => !nextVisible && onclose()}>
    {#snippet customSnippet()}
        <div class="entity-settings-dialog" class:statistics-settings={cardType === 'statistics-graph'} role="dialog" aria-modal="true" aria-label={dialogTitle}>
            <header>
                <button type="button" aria-label={$_('common.close')} onclick={onclose}><SvgIcon name="mdi:close" /></button>
                <strong>{dialogTitle}</strong>
            </header>
            <div class="entity-settings-dialog-content">
                {#key session}
                    <div class="entity-settings">
                        {#if layoutTabAvailable}<ModalTabs value={activeTab} ariaLabel={$_('page.screen.entitySettings')} options={[{ value: 'config', label: $_('page.screen.config') }, { value: 'layout', label: $_('page.screen.layout') }]} onchange={(value) => { activeTab = value as 'config' | 'layout'; }} />{/if}
                        <div class="entity-settings-fields">
                            {#if previewDraft}
                                {#if cardType === 'statistics-graph'}<StatisticsGraphEditor value={previewDraft.data} onchange={updateDraft} />
                                {:else if cardType.startsWith('energy-')}<EnergyCardEditor type={cardType} value={previewDraft.data} onchange={updateDraft} />
                                {:else}<TileCardEditor value={previewDraft.data} {mode} tab={activeTab} onchange={updateDraft} />{/if}
                            {/if}
                        </div>
                    </div>
                    <div class="entity-settings-preview">{#if previewDraft}<CardEditorPreview card={previewDraft} {mode} />{/if}</div>
                {/key}
            </div>
            <footer>
                <button class="delete-entity-button" type="button" onclick={isCreate ? onclose : remove}>{$_(isCreate ? 'common.cancel' : mode === 'badge' ? 'page.screen.deleteBadge' : 'page.screen.deleteCard')}</button>
                <button class="save-entity-button" type="button" disabled={!canSave} onclick={save}>{$_('common.save')}</button>
            </footer>
        </div>
    {/snippet}
</Modal>

<style lang="scss">
    .save-entity-button:disabled { opacity:0.5; cursor:not-allowed; }
    .entity-settings-dialog {
        --entity-field-bg: #f3f3f3;
        --entity-preview-bg: rgb(249, 249, 249);
        --interaction-menu-bg: #fff;
        --interaction-menu-border: rgba(25, 40, 60, 0.18);
        --feature-empty-background: rgb(225, 243, 252);
        --feature-add-background: rgb(223, 243, 252);
        --feature-add-color: rgb(0, 154, 199);
        --feature-add-text-color: rgb(20, 20, 20);
        box-sizing: border-box;
        display: flex;
        width: min(62.5rem, calc(100vw - 2rem));
        height: min(44.1875rem, calc(100dvh - 2rem));
        overflow: hidden;
        flex-direction: column;
        border-radius: 1.25rem;
        background: var(--body-inner-level-2);
        color: var(--bs-body-color);
        font-size: 0.875rem;
    }
    :global([data-bs-theme='dark']) .entity-settings-dialog {
        --entity-field-bg: #454545;
        --entity-preview-bg: rgba(17,17,17,1);
        --interaction-menu-bg: #303132;
        --interaction-menu-border: rgba(207, 220, 234, 0.85);
        --feature-empty-background: rgb(25, 43, 52);
        --feature-add-background: #003b4d;
        --feature-add-color: #00c8f8;
        --feature-add-text-color: rgb(225, 225, 225);
        --ha-color-fill-primary-normal-resting: #003b4d;
        --ha-color-on-primary-normal: #00c8f8;
        --body-inner-level-2: #303132;
        --bs-border-color: #515253;
    }
    header {
        display: flex;
        min-height: 4.0625rem;
        padding: 0 1.25rem;
        flex: 0 0 auto;
        align-items: center;
        gap: 0.75rem;
        border-bottom: 0.0625rem solid var(--bs-border-color);
    }
    header button {
        display: inline-flex;
        padding: 0;
        flex: 0 0 auto;
        border: 0;
        background: transparent;
        color: inherit;
        font-size: 1.5rem;
    }
    header strong {
        min-width: 0;
        overflow: hidden;
        font-size: 1.125rem;
        font-weight: 500;
        text-overflow: ellipsis;
        white-space: nowrap;
    }
    .entity-settings-dialog-content {
        display: grid;
        min-height: 0;
        flex: 1 1 auto;
        overflow-y: auto;
        scrollbar-width: none;
        grid-template-columns: 350px 650px;
        border-bottom: 0.0625rem solid var(--bs-border-color);
    }
    .entity-settings-dialog-content::-webkit-scrollbar {
        display: none;
        width: 0;
        height: 0;
    }
    .entity-settings {
        min-width: 0;
    }
    .entity-settings-fields {
        padding: 0.75rem;
    }
    .entity-settings-preview {
        min-width: 0;
        padding: 0.75rem;
        border-left: 0.0625rem solid var(--bs-border-color);
    }
    footer {
        display: flex;
        min-height: 5rem;
        padding: 1.25rem 1.125rem;
        flex: 0 0 auto;
        align-items: center;
        justify-content: flex-end;
        gap: 1.5rem;
    }
    footer button {
        width: 7.5rem;
        max-width: calc((100% - 1.5rem) / 2);
        min-height: 2.5rem;
        border: 0;
        border-radius: 1.25rem;
        font-size: 1rem;
    }
    .delete-entity-button {
        background: rgba(241, 82, 75, 0.2);
        color: #f1524b;
    }
    .save-entity-button {
        background: var(--primary-button-bg);
        color: white;
    }
    @media (max-width: 64.5rem) {
        .entity-settings-dialog-content {
            grid-template-columns: minmax(0, 7fr) minmax(0, 13fr);
        }
    }
    @media (min-width: 43.8125rem) {
        .entity-settings-dialog-content {
            grid-template-rows: minmax(0, 1fr);
            overflow: hidden;
        }
        .entity-settings {
            display: flex;
            min-height: 0;
            overflow: hidden;
            flex-direction: column;
        }
        .entity-settings-fields {
            min-height: 0;
            flex: 1 1 auto;
            overflow-x: hidden;
            overflow-y: auto;
            overscroll-behavior: contain;
        }
        .entity-settings-preview {
            min-height: 0;
            overflow-x: hidden;
            overflow-y: auto;
            overscroll-behavior: contain;
        }
    }
    @media (max-width: 43.75rem) {
        .entity-settings-dialog {
            width: 100%;
            max-width: 100%;
            height: min(42.875rem, calc(100dvh - 1rem));
            border-radius: 1.25rem 1.25rem 0 0;
        }
        header {
            padding-inline: 0.75rem;
        }
        .entity-settings-dialog-content {
            grid-template-columns: minmax(0, 1fr);
            align-content: start;
            width: 100%;
            min-width: 0;
            border-bottom: 0;
        }
        .entity-settings {
            width: 100%;
            min-width: 0;
        }
        .entity-settings-preview {
            padding: 0 0.75rem 0.75rem;
            border-left: 0;
        }
        .statistics-settings .entity-settings-dialog-content {
            display: flex;
            flex-direction: column;
        }
        .statistics-settings .entity-settings,
        .statistics-settings .entity-settings-preview {
            flex: 0 0 auto;
        }
        footer {
            justify-content: center;
            padding: 1.25rem 0.75rem calc(1.25rem + env(safe-area-inset-bottom));
        }
    }
</style>
