const {Collapse} = require('./Collapse');
const {UnmountClosed} = require('./UnmountClosed');
const {CollapseGroup, CollapseGroupItem} = require('./CollapseGroup');


// Default export
module.exports = UnmountClosed;


// Extra "named exports"
UnmountClosed.Collapse = Collapse;
UnmountClosed.UnmountClosed = UnmountClosed;
UnmountClosed.CollapseGroup = CollapseGroup;
UnmountClosed.CollapseGroupItem = CollapseGroupItem;
