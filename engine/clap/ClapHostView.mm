// macOS only (Objective-C++): the native view a CLAP plugin's window is put into.
#include "clap/ClapHostView.h"

#import <Cocoa/Cocoa.h>

/** Counts from the top, as JUCE's views do, so a plugin's view stays at the top while resizing. */
@interface LabelClapHostView : NSView
@end

@implementation LabelClapHostView
- (BOOL) isFlipped { return YES; }
@end

namespace label::clap
{

void createHostView (juce::NSViewComponent& component)
{
    auto* view = [[LabelClapHostView alloc] initWithFrame: NSMakeRect (0, 0, component.getWidth(), component.getHeight())];
    component.setView (view); // keeps it
    [view release];
}

} // namespace label::clap
