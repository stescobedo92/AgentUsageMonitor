#import <AppKit/AppKit.h>

#include "platform/error.h"
#include "ui/live.h"
#include "ui/updates.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace {
NSString* stringFrom(const std::string& text) {
    // AppKit raises an exception for a nil string, which invalid UTF-8 would produce.
    NSString* value = [NSString stringWithUTF8String:text.c_str()];
    return value ? value : @"";
}

struct Line {
    bool heading;
    std::array<std::string, 3> columns;
};

NSButton* button(NSString* title, id target, SEL action) {
    return [NSButton buttonWithTitle:title target:target action:action];
}

NSMenuItem* command(NSString* title, NSString* shortcut, id target, SEL action) {
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:shortcut];
    item.target = target;
    return item;
}
} // namespace

@interface Monitor : NSObject <NSApplicationDelegate, NSWindowDelegate, NSPopoverDelegate>
- (void)open:(id)sender;
- (void)refresh:(id)sender;
- (void)limits:(id)sender;
@end

@interface ReportController : NSViewController <NSTableViewDataSource, NSTableViewDelegate> {
    std::vector<Line> _lines;
}
@property(nonatomic, weak) Monitor* owner;
@property(nonatomic) BOOL compact;
@property(nonatomic, strong) NSTableView* table;
@property(nonatomic, strong) NSTextField* summary;
@property(nonatomic, strong) NSButton* refreshButton;
- (void)displayReport:(const aum::Report&)report;
@end

@implementation ReportController
- (void)loadView {
    NSView* view = [[NSView alloc] initWithFrame:self.compact ? NSMakeRect(0, 0, 450, 430)
                                                            : NSMakeRect(0, 0, 760, 600)];
    NSTextField* heading = [NSTextField labelWithString:self.compact ? @"Local usage" : @"Local agents"];
    heading.font = [NSFont systemFontOfSize:self.compact ? 17 : 23 weight:NSFontWeightSemibold];
    self.refreshButton = button(@"Refresh", self.owner, @selector(refresh:));
    self.summary = [NSTextField labelWithString:@"Reading local data…"];
    self.summary.textColor = NSColor.secondaryLabelColor;
    self.summary.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];

    NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:view.bounds];
    scroll.hasVerticalScroller = YES;
    scroll.hasHorizontalScroller = YES;
    scroll.borderType = NSBezelBorder;
    self.table = [[NSTableView alloc] initWithFrame:scroll.contentView.bounds];
    self.table.usesAlternatingRowBackgroundColors = YES;
    self.table.rowHeight = 25;
    self.table.columnAutoresizingStyle = NSTableViewFirstColumnOnlyAutoresizingStyle;
    [self.table setAccessibilityLabel:@"Usage by agent"];
    for (NSString* name in @[@"Metric", @"Value", @"Unit"]) {
        NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:name];
        column.title = name;
        const BOOL first = [name isEqualToString:@"Metric"];
        const BOOL number = [name isEqualToString:@"Value"];
        column.minWidth = first ? 150 : (number ? 125 : 84);
        column.width = first ? (self.compact ? 170 : 315) : (number ? 135 : 92);
        if (number) column.headerCell.alignment = NSTextAlignmentRight;
        [self.table addTableColumn:column];
    }
    self.table.delegate = self;
    self.table.dataSource = self;
    scroll.documentView = self.table;
    NSButton* details = self.compact ? button(@"Open window", self.owner, @selector(open:))
                                     : button(@"Sources and limits", self.owner, @selector(limits:));
    NSButton* exit = button(@"Quit", NSApp, @selector(terminate:));
    for (NSView* item in @[heading, self.refreshButton, self.summary, scroll, details, exit]) {
        item.translatesAutoresizingMaskIntoConstraints = NO;
        [view addSubview:item];
    }
    const CGFloat gap = self.compact ? 14 : 20;
    [NSLayoutConstraint activateConstraints:@[
        [heading.leadingAnchor constraintEqualToAnchor:view.leadingAnchor constant:gap],
        [heading.topAnchor constraintEqualToAnchor:view.topAnchor constant:gap],
        [self.refreshButton.centerYAnchor constraintEqualToAnchor:heading.centerYAnchor],
        [self.refreshButton.trailingAnchor constraintEqualToAnchor:view.trailingAnchor constant:-gap],
        [self.summary.topAnchor constraintEqualToAnchor:heading.bottomAnchor constant:6],
        [self.summary.leadingAnchor constraintEqualToAnchor:heading.leadingAnchor],
        [self.summary.trailingAnchor constraintEqualToAnchor:self.refreshButton.trailingAnchor],
        [scroll.topAnchor constraintEqualToAnchor:self.summary.bottomAnchor constant:12],
        [scroll.leadingAnchor constraintEqualToAnchor:heading.leadingAnchor],
        [scroll.trailingAnchor constraintEqualToAnchor:self.refreshButton.trailingAnchor],
        [scroll.bottomAnchor constraintEqualToAnchor:details.topAnchor constant:-12],
        [details.leadingAnchor constraintEqualToAnchor:heading.leadingAnchor],
        [details.bottomAnchor constraintEqualToAnchor:view.bottomAnchor constant:-gap],
        [exit.trailingAnchor constraintEqualToAnchor:scroll.trailingAnchor],
        [exit.centerYAnchor constraintEqualToAnchor:details.centerYAnchor]
    ]];
    self.view = view;
}

- (std::vector<Line>)linesFrom:(const aum::Report&)report {
    std::vector<Line> lines;
    for (const auto& section : report.sections) {
        lines.push_back({true, {section.heading(self.compact), "", ""}});
        const bool primaryOnly = self.compact && std::any_of(section.rows.begin(), section.rows.end(),
            [](const auto& row) { return row.primary; });
        for (const auto& row : section.rows) {
            if (primaryOnly && !row.primary) continue;
            lines.push_back({false, {row.metric, row.amount, row.unit}});
        }
    }
    return lines;
}

- (void)displayReport:(const aum::Report&)report {
    // Built aside, so that a failure leaves the rows that the table already counted.
    auto lines = [self linesFrom:report];
    // Keeps the scroll position and the selection when only numbers differ.
    const bool sameRows = std::equal(lines.begin(), lines.end(), _lines.begin(), _lines.end(),
        [](const Line& a, const Line& b) { return a.heading == b.heading && a.columns[0] == b.columns[0]; });
    if (sameRows) {
        NSMutableIndexSet* changed = [NSMutableIndexSet indexSet];
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].columns != _lines[i].columns) [changed addIndex:i];
        }
        _lines = std::move(lines);
        NSRange columns = NSMakeRange(0, self.table.tableColumns.count);
        [self.table reloadDataForRowIndexes:changed columnIndexes:[NSIndexSet indexSetWithIndexesInRange:columns]];
    } else {
        _lines = std::move(lines);
        [self.table reloadData];
    }
    self.summary.stringValue = stringFrom(report.summary);
    self.refreshButton.enabled = YES;
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)table {
    return static_cast<NSInteger>(_lines.size());
}

- (BOOL)tableView:(NSTableView*)table isGroupRow:(NSInteger)row {
    // AppKit calls these methods, so they must not throw for an unexpected row.
    // A negative one becomes a large unsigned value.
    return static_cast<NSUInteger>(row) < _lines.size() && _lines[row].heading;
}

- (NSView*)tableView:(NSTableView*)table viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row {
    if (static_cast<NSUInteger>(row) >= _lines.size()) return nil;
    const auto& line = _lines[row];
    const NSUInteger index = line.heading || !column ? 0 : [table.tableColumns indexOfObject:column];
    if (index >= line.columns.size()) return nil;
    NSTextField* field = [NSTextField labelWithString:stringFrom(line.columns[index])];
    field.toolTip = field.stringValue;
    field.lineBreakMode = NSLineBreakByTruncatingTail;
    if (line.heading) {
        field.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    } else if (index == 1) {
        field.alignment = NSTextAlignmentRight;
        field.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightMedium];
        field.selectable = YES;
    }
    return field;
}
@end

@implementation Monitor {
    NSWindow* _window;
    NSStatusItem* _item;
    NSPopover* _popover;
    ReportController* _full;
    ReportController* _compact;
    BOOL _displayed;
    std::optional<aum::Report> _usage;
    std::optional<aum::LiveReport> _agents;
    std::unique_ptr<aum::Updates> _updates;
    std::unique_ptr<aum::LiveAgents> _live;
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
    __weak Monitor* weakSelf = self;
    aum::contain("start", [&] {
        _updates = std::make_unique<aum::Updates>([weakSelf] {
            dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf collect]; });
        });
        _live = std::make_unique<aum::LiveAgents>([weakSelf] {
            dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf collectAgents]; });
        });
    }, [] {});
    NSMenu* menu = [NSMenu new];
    NSMenuItem* root = [NSMenuItem new];
    [menu addItem:root];
    root.submenu = [NSMenu new];
    [root.submenu addItem:command(@"Show usage", @"", self, @selector(showPanel:))];
    [root.submenu addItem:command(@"Open window", @"o", self, @selector(open:))];
    [root.submenu addItem:command(@"Refresh", @"r", self, @selector(refresh:))];
    [root.submenu addItem:command(@"Sources and limits", @"", self, @selector(limits:))];
    [root.submenu addItem:NSMenuItem.separatorItem];
    [root.submenu addItem:command(@"Quit", @"q", NSApp, @selector(terminate:))];
    NSApp.mainMenu = menu;

    _full = [ReportController new];
    _full.owner = self;
    _window = [NSWindow windowWithContentViewController:_full];
    _window.title = @"Agent Usage Monitor";
    _window.contentMinSize = NSMakeSize(600, 360);
    _window.releasedWhenClosed = NO;
    _window.delegate = self;
    [_window center];

    _compact = [ReportController new];
    _compact.compact = YES;
    _compact.owner = self;
    _popover = [NSPopover new];
    _popover.behavior = NSPopoverBehaviorTransient;
    _popover.delegate = self;
    _popover.contentViewController = _compact;
    _popover.contentSize = _compact.view.frame.size;

    _item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    _item.button.image = [NSImage imageWithSystemSymbolName:@"chart.bar.fill" accessibilityDescription:@"Agent usage"];
    _item.button.toolTip = @"Agent Usage Monitor";
    _item.button.target = self;
    _item.button.action = @selector(statusAction:);
    [_item.button sendActionOn:NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp];
    if (!_item.button.image || !_item.visible) {
        if (_item) [NSStatusBar.systemStatusBar removeStatusItem:_item];
        _item = nil;
        [self open:nil];
        NSAlert* alert = [NSAlert new];
        alert.messageText = @"Menu bar icon unavailable";
        alert.informativeText = @"Closing the window will quit the app.";
        [alert beginSheetModalForWindow:_window completionHandler:nil];
    }
}

- (void)statusAction:(id)sender {
    if (NSApp.currentEvent.type == NSEventTypeRightMouseUp) {
        NSMenu* menu = [NSMenu new];
        [menu addItem:command(@"Show usage", @"", self, @selector(showPanel:))];
        [menu addItem:command(@"Open window", @"", self, @selector(open:))];
        [menu addItem:NSMenuItem.separatorItem];
        [menu addItem:command(@"Quit", @"", NSApp, @selector(terminate:))];
        [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, NSHeight(_item.button.bounds))
                               inView:_item.button];
    } else if (_popover.shown) {
        [_popover performClose:nil];
    } else {
        [self showPanel:nil];
    }
}

- (void)showPanel:(id)sender {
    if (!_item) {
        [self open:nil];
        return;
    }
    [_popover showRelativeToRect:_item.button.bounds ofView:_item.button preferredEdge:NSRectEdgeMinY];
    [self update:NO];
}

- (void)open:(id)sender {
    [_popover performClose:nil];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    if (@available(macOS 14.0, *)) {
        [NSApp activate];
    } else {
        [NSApp activateIgnoringOtherApps:YES];
    }
    [_window makeKeyAndOrderFront:nil];
    [self update:NO];
}

- (BOOL)applicationShouldHandleReopen:(NSApplication*)app hasVisibleWindows:(BOOL)flag {
    [self open:nil];
    return NO;
}

- (BOOL)windowShouldClose:(NSWindow*)sender {
    if (_item && _item.visible) {
        [sender orderOut:nil];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    } else {
        [NSApp terminate:nil];
    }
    return NO;
}

- (void)refresh:(id)sender {
    [self update:YES];
}

- (void)update:(BOOL)everything {
    bool started = false;
    aum::contain("start refresh", [&] { started = _updates && _updates->request(everything); }, [] {});
    if (!started) {
        [self fail:@"Unable to start reading local data. Try refreshing."];
        return;
    }
    // The shown numbers stay until new ones arrive.
    if (!everything && _displayed) return;
    _full.refreshButton.enabled = _compact.refreshButton.enabled = NO;
    _full.summary.stringValue = _compact.summary.stringValue = @"Reading local data…";
}

- (void)collect {
    // The run loop must not see an exception.
    aum::contain("display report", [&] {
        if (auto report = _updates->take()) {
            _displayed = !report->sections.empty();
            _usage = std::move(report);
            [self display];
        }
    }, [&] { [self fail:@"Unable to display usage. Try refreshing."]; });
}

- (void)collectAgents {
    aum::contain("display agents", [&] {
        if (auto agents = _live->take()) {
            _agents = std::move(agents);
            [self display];
        }
    }, [&] { [self fail:@"Unable to display running agents. Try refreshing."]; });
}

// Live agents wait for the first numbers, so the tables are filled once.
- (void)display {
    if (!_usage) return;
    const auto report = _agents ? aum::withAgents(*_usage, *_agents) : *_usage;
    [_full displayReport:report];
    [_compact displayReport:report];
}

// Looks for agents only while somebody can see them.
- (void)visibilityChanged {
    const bool window = _window.visible && (_window.occlusionState & NSWindowOcclusionStateVisible) != 0;
    const bool panel = _popover.shown;
    aum::contain("window changed", [&] {
        if (_live) _live->show(window || panel);
    }, [] {});
}

- (void)windowDidChangeOcclusionState:(NSNotification*)notification {
    [self visibilityChanged];
}

- (void)popoverDidShow:(NSNotification*)notification {
    [self visibilityChanged];
}

- (void)popoverDidClose:(NSNotification*)notification {
    [self visibilityChanged];
}

- (void)fail:(NSString*)message {
    _full.summary.stringValue = _compact.summary.stringValue = message;
    _full.refreshButton.enabled = _compact.refreshButton.enabled = YES;
}

- (void)limits:(id)sender {
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"Sources and limits";
    alert.informativeText = [NSString stringWithUTF8String:aum::limits];
    [alert beginSheetModalForWindow:_window completionHandler:nil];
}

- (void)applicationWillTerminate:(NSNotification*)notification {
    // AppKit ends the process without returning to main.
    if (_updates) _updates->stop();
    if (_live) _live->stop();
    if (_item) [NSStatusBar.systemStatusBar removeStatusItem:_item];
}
@end

int main() {
    @autoreleasepool {
        NSApplication* app = NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        __attribute__((objc_precise_lifetime)) Monitor* monitor = [Monitor new];
        app.delegate = monitor;
        [app run];
    }
    return 0;
}
