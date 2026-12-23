import { t } from "../i18n/i18n";
import { Menu, type MenuItem } from "./Menu";

/** What a toolbar has no room for (useFit): shown only at the levels where something is left out. */
export function MoreMenu({ items }: { items: MenuItem[] }) {
  // Nothing before the first separator (what would be there still fits in the bar).
  const first = items.findIndex((item) => !("separator" in item));
  return (
    <div className="bar-more">
      <Menu
        label={t("More")}
        items={first < 0 ? [] : items.slice(first)}
        buttonClassName="icon-button"
        buttonContent={
          <>
            <span className="sr-only">{t("More")}</span>
            <svg viewBox="0 0 16 16" aria-hidden="true">
              <path d="M3 8h.01M8 8h.01M13 8h.01" strokeWidth="2.5" />
            </svg>
          </>
        }
      />
    </div>
  );
}
