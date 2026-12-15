export const SCREEN_CARD_CATALOG = [
    {
        id: 'core', labelKey: 'page.screen.coreCards', cards: [
            { type: 'tile', labelKey: 'page.screen.tileCard', descriptionKey: 'page.screen.cardDescription.tile' },
            { type: 'statistics-graph', labelKey: 'page.screen.statisticsGraph', descriptionKey: 'page.screen.cardDescription.statisticsGraph' },
        ],
    },
    {
        id: 'energy', labelKey: 'page.screen.energyCards', cards: [
            { type: 'energy-date-selection', labelKey: 'page.screen.energyDatePicker', descriptionKey: 'page.screen.cardDescription.energyDatePicker' },
            { type: 'energy-distribution', labelKey: 'page.screen.energyDistribution', descriptionKey: 'page.screen.cardDescription.energyDistribution' },
            { type: 'energy-usage-graph', labelKey: 'page.screen.energyUsageGraph', descriptionKey: 'page.screen.cardDescription.energyUsageGraph' },
            { type: 'energy-sources-table', labelKey: 'page.screen.energySourcesTable', descriptionKey: 'page.screen.cardDescription.energySourcesTable' },
        ],
    },
];
