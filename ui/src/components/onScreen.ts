type Told = (onScreen: boolean) => void;

const told = new WeakMap<Element, Told>();
let observer: IntersectionObserver | null = null;

/** Says when an element comes into sight or leaves it (scrolled away, or in a closed panel), first with
    how it is now, so what moves all the time needn't be drawn where nobody sees it. One observer for
    all: a big song has hundreds of these. Returns the function that stops it. */
export function watchOnScreen(element: Element, tell: Told) {
  observer ??= new IntersectionObserver((entries) => {
    for (const entry of entries) told.get(entry.target)?.(entry.isIntersecting);
  });
  told.set(element, tell);
  observer.observe(element);
  return () => {
    told.delete(element);
    observer?.unobserve(element);
  };
}
