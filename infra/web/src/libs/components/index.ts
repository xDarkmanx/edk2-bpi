// libs/components/index.ts

// Buttons component
export { AfrButton } from './button';
export { AfrIconButton } from './icon-button';
export { AfrPanelButton } from './panel-button';
export { AfrCardButton } from './card-button';
export { AfrRolesButton } from './roles-button';

// Card component
export { AfrCard } from './card';

// Dialog component
export { DialogService, AfrDialog } from './dialog';

// Input component
export { AfrInput } from './input';

// Select component
export { AfrSelOptDirective, AfrSelect } from './select';
export type { SelectOptions, SelectOptionsCtx } from './select';

// DataTable component
export { AfrDataTable, DtColDirective } from './datatable';
export type { DataRow } from './datatable';

// Panel component
export { AfrPanel, PanelHeaderBody } from './panel';

// Toastr
export { AfrToastr, ToastrService } from './toastr';
export type { ToastrItem } from './toastr';

// Tabs
export { AfrTab, AfrTabDirective } from './tab';

// Picker
// DateTime
export { AfrDtPicker } from './dt-picker';
export type {
  DateParams,
  PickerConfig,
  PickerTimeOption,
  PickerDateRange,
  PickerMode,
  PickerTimeValue,
  PickerValue,
  DateInfo,
  CalendarDay,
  MonthInfo,
  MonthData,
  WeekDayInfo,
  YearParams,
  YearData
} from './dt-picker';

// Icon
export { AfrIconPicker, getFaIcons } from './icon-picker';
export type {
  FaIconOption,
  FaStyle
} from './icon-picker';

// Toggle
export { AfrToggle } from './toggle';

// Badge
export { AfrBadge } from './badge';
export type { BadgeVariant } from './badge';

// Pagination
export { AfrPagination } from './pagination';

// Tooltip
export { AfrTooltip } from './tooltip';
export type { TooltipPlacement } from './tooltip';

// Dropdown
export { AfrDropdown } from './dropdown';
export type { DropdownPlacement } from './dropdown';

// Dropdown item
export { AfrDropdownItem } from './dropdown-item';

// Button (режимы/варианты)
export type { ButtonMode, ButtonVariant, ButtonSize } from './button';


// Dadata
export {
  AfrDaData,
  DaDataService,
  DaDataValidator,
  DaDataConfigDefault
} from './dadata';

export type {
  DaDataSuggestion,
  DaDataResponse,
  DaDataAddress,
  DaDataBank,
  DaDataConfig,
  DaDataEmail,
  DaDataFio,
  DaDataParty
} from './dadata';

// TreeView
export {
  AfrTreeview,
  TreeViewDirective
} from './treeview';

// Avatars
export type {
  AvatarConfig
} from './avatar';

export {
  AfrAvatar,
  AvatarService,
  AvatarSource,
  AVATAR_CONFIG
} from './avatar';

// Legend
export { AfrLegend } from './legend';

// TextArea
export { AfrTextArea } from './textarea';

// Markdown
export { AfrMarkdown } from './markdown';

// BranchSelector
export { AfrBranchSelector } from './branch-selector/branch-selector';
export type { BranchItem } from './branch-selector/branch-selector';

// FileIcon (Gitea Material Icon Theme)
export { AfrFileIcon } from './file-icon/file-icon';

// ActivityChart (lightweight-charts)
export { AfrActivityChart } from './activity-chart/activity-chart';
export type { ActivityDay } from './activity-chart/models/activity-day';

// Heatmap (GitHub/Gitea-style calendar contribution grid)
export { AfrHeatmap } from './heatmap/heatmap';

// IssueRef (#N → issue link)
export { AfrIssueRef } from './issue-ref/issue-ref';

// CodeEditor (CodeMirror 6 wrapper)
export { AfrCodeEditor, langByFilename } from './code-editor';
export type { EditorLanguage } from './code-editor';
