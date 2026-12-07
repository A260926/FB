import Module from '../../core/Module.js';
import Helpers from '../../core/tools/Helpers.js';

export default class MoveColumns extends Module{

	static moduleName = "moveColumn";
	
	constructor(table){
		super(table);
		
		this.placeholderElement = this.createPlaceholderElement();
		this.hoverElement = false; //floating column header element
		this.checkTimeout = false; //click check timeout holder
		this.checkPeriod = 250; //period to wait on mousedown to consider this a move and not a click
		this.moving = false; //currently moving column
		this.toCol = false; //destination column
		this.toColAfter = false; //position of moving column relative to the destination column
		this.startX = 0; //starting position within header element
		this.autoScrollMargin = 40; //auto scroll on edge when within margin
		this.autoScrollStep = 5; //auto scroll distance in pixels
		this.autoScrollTimeout = false; //auto scroll timeout
		this.touchMove = false;

		//column tree relocation drag state (movableColumnGroups mode)
		this.treeMoving = false; //column or group currently being dragged
		this.treeDrop = null; //current validated drop target {column, placement}
		this.dropMarker = null; //drop position marker element
		this.dropInsideEl = null; //group element currently highlighted for an inside drop
		this.suppressClick = false; //swallow the click that follows a finished or cancelled drag
		this.suppressClickTimeout = false; //reset holder for the click suppressor
		this.clickSuppressor = null; //document level capture phase click suppressor

		this.moveHover = this.moveHover.bind(this);
		this.endMove = this.endMove.bind(this);

		this.treeMoveHover = this.treeMoveHover.bind(this);
		this.endTreeMove = this.endTreeMove.bind(this);
		this.keyTreeMove = this.keyTreeMove.bind(this);

		this.registerTableOption("movableColumns", false); //enable movable columns
		this.registerTableOption("movableColumnGroups", false); //enable dragging columns and groups across the column tree
	}
	
	createPlaceholderElement(){
		var el = document.createElement("div");
		
		el.classList.add("tabulator-col");
		el.classList.add("tabulator-col-placeholder");
		
		return el;
	}
	
	initialize(){
		if(this.table.options.movableColumns){
			this.subscribe("column-init", this.initializeColumn.bind(this));
			this.subscribe("alert-show", this.abortMove.bind(this));

			if(this.table.options.movableColumnGroups){
				//swallow the click that follows a completed or cancelled tree drag
				//so it cannot trigger an accidental header sort
				this.clickSuppressor = (e) => {
					if(this.suppressClick){
						this.suppressClick = false;
						clearTimeout(this.suppressClickTimeout);
						e.stopPropagation();
						e.preventDefault();
					}
				};

				document.addEventListener("click", this.clickSuppressor, true);

				this.subscribe("table-destroy", () => {
					document.removeEventListener("click", this.clickSuppressor, true);
					this.cleanupTreeDrag();
				});
			}
		}
	}

	abortMove(){
		clearTimeout(this.checkTimeout);
	}

	initializeColumn(column){
		if(this.table.options.movableColumnGroups){
			this.initializeTreeColumn(column);
		}else{
			this.initializeMovableColumn(column);
		}
	}

	initializeMovableColumn(column){
		var self = this,
		config = {},
		colEl;

		if(!column.modules.frozen && !column.isGroup && !column.isRowHeader){
			colEl = column.getElement();
			
			config.mousemove = function(e){
				if(column.parent === self.moving.parent){
					if((((self.touchMove ? e.touches[0].pageX : e.pageX) - Helpers.elOffset(colEl).left) + self.table.columnManager.contentsElement.scrollLeft) > (column.getWidth() / 2)){
						if(self.toCol !== column || !self.toColAfter){
							colEl.parentNode.insertBefore(self.placeholderElement, colEl.nextSibling);
							self.moveColumn(column, true);
						}
					}else{
						if(self.toCol !== column || self.toColAfter){
							colEl.parentNode.insertBefore(self.placeholderElement, colEl);
							self.moveColumn(column, false);
						}
					}
				}
			}.bind(self);
			
			colEl.addEventListener("mousedown", function(e){
				self.touchMove = false;
				if(e.which === 1){
					self.checkTimeout = setTimeout(function(){
						self.startMove(e, column);
					}, self.checkPeriod);
				}
			});
			
			colEl.addEventListener("mouseup", function(e){
				if(e.which === 1){
					if(self.checkTimeout){
						clearTimeout(self.checkTimeout);
					}
				}
			});
			
			self.bindTouchEvents(column);
		}
		
		column.modules.moveColumn = config;
	}
	
	bindTouchEvents(column){
		var colEl = column.getElement(),
		startXMove = false, //shifting center position of the cell
		nextCol, prevCol, nextColWidth, prevColWidth, nextColWidthLast, prevColWidthLast;
		
		colEl.addEventListener("touchstart", (e) => {
			this.checkTimeout = setTimeout(() => {
				this.touchMove = true;
				nextCol = column.nextColumn();
				nextColWidth = nextCol ? nextCol.getWidth()/2 : 0;
				prevCol = column.prevColumn();
				prevColWidth = prevCol ? prevCol.getWidth()/2 : 0;
				nextColWidthLast = 0;
				prevColWidthLast = 0;
				startXMove = false;
				
				this.startMove(e, column);
			}, this.checkPeriod);
		}, {passive: true});
		
		colEl.addEventListener("touchmove", (e) => {
			var diff, moveToCol;
			
			if(this.moving){
				this.moveHover(e);
				
				if(!startXMove){
					startXMove = e.touches[0].pageX;
				}
				
				diff = e.touches[0].pageX - startXMove;
				
				if(diff > 0){
					if(nextCol && diff - nextColWidthLast > nextColWidth){
						moveToCol = nextCol;
						
						if(moveToCol !== column){
							startXMove = e.touches[0].pageX;
							moveToCol.getElement().parentNode.insertBefore(this.placeholderElement, moveToCol.getElement().nextSibling);
							this.moveColumn(moveToCol, true);
						}
					}
				}else{
					if(prevCol && -diff - prevColWidthLast >  prevColWidth){
						moveToCol = prevCol;
						
						if(moveToCol !== column){
							startXMove = e.touches[0].pageX;
							moveToCol.getElement().parentNode.insertBefore(this.placeholderElement, moveToCol.getElement());
							this.moveColumn(moveToCol, false);
						}
					}
				}
				
				if(moveToCol){
					nextCol = moveToCol.nextColumn();
					nextColWidthLast = nextColWidth;
					nextColWidth = nextCol ? nextCol.getWidth() / 2 : 0;
					prevCol = moveToCol.prevColumn();
					prevColWidthLast = prevColWidth;
					prevColWidth = prevCol ? prevCol.getWidth() / 2 : 0;
				}
			}
		}, {passive: true});
		
		colEl.addEventListener("touchend", (e) => {
			if(this.checkTimeout){
				clearTimeout(this.checkTimeout);
			}
			if(this.moving){
				this.endMove(e);
			}
		});
	}
	
	startMove(e, column){
		var element = column.getElement(),
		headerElement = this.table.columnManager.getContentsElement(),
		headersElement = this.table.columnManager.getHeadersElement();
		
		//Prevent moving columns when range selection is active
		if(this.table.modules.selectRange && this.table.modules.selectRange.columnSelection){
			if(this.table.modules.selectRange.mousedown && this.table.modules.selectRange.selecting === "column"){
				return;
			}
		}

		this.moving = column;
		this.startX = (this.touchMove ? e.touches[0].pageX : e.pageX) - Helpers.elOffset(element).left;
		
		this.table.element.classList.add("tabulator-block-select");
		
		//create placeholder
		this.placeholderElement.style.width = column.getWidth() + "px";
		this.placeholderElement.style.height = column.getHeight() + "px";
		
		element.parentNode.insertBefore(this.placeholderElement, element);
		element.parentNode.removeChild(element);
		
		//create hover element
		this.hoverElement = element.cloneNode(true);
		this.hoverElement.classList.add("tabulator-moving");
		
		headerElement.appendChild(this.hoverElement);
		
		this.hoverElement.style.left = "0";
		this.hoverElement.style.bottom = (headerElement.clientHeight - headersElement.offsetHeight) + "px";
		
		if(!this.touchMove){
			this._bindMouseMove();
			
			document.body.addEventListener("mousemove", this.moveHover);
			document.body.addEventListener("mouseup", this.endMove);
		}
		
		this.moveHover(e);

		this.dispatch("column-moving", e, this.moving);
	}
	
	_bindMouseMove(){
		this.table.columnManager.columnsByIndex.forEach(function(column){
			if(column.modules.moveColumn.mousemove){
				column.getElement().addEventListener("mousemove", column.modules.moveColumn.mousemove);
			}
		});
	}
	
	_unbindMouseMove(){
		this.table.columnManager.columnsByIndex.forEach(function(column){
			if(column.modules.moveColumn.mousemove){
				column.getElement().removeEventListener("mousemove", column.modules.moveColumn.mousemove);
			}
		});
	}
	
	moveColumn(column, after){
		var movingCells = this.moving.getCells();
		
		this.toCol = column;
		this.toColAfter = after;
		
		if(after){
			column.getCells().forEach(function(cell, i){
				var cellEl = cell.getElement(true);
				
				if(cellEl.parentNode && movingCells[i]){
					cellEl.parentNode.insertBefore(movingCells[i].getElement(), cellEl.nextSibling);
				}
			});
		}else{
			column.getCells().forEach(function(cell, i){
				var cellEl = cell.getElement(true);
				
				if(cellEl.parentNode && movingCells[i]){
					cellEl.parentNode.insertBefore(movingCells[i].getElement(), cellEl);
				}
			});
		}
	}
	
	endMove(e){
		if(e.which === 1 || this.touchMove){
			this._unbindMouseMove();
			
			this.placeholderElement.parentNode.insertBefore(this.moving.getElement(), this.placeholderElement.nextSibling);
			this.placeholderElement.parentNode.removeChild(this.placeholderElement);
			this.hoverElement.parentNode.removeChild(this.hoverElement);
			
			this.table.element.classList.remove("tabulator-block-select");
			
			if(this.toCol){
				this.table.columnManager.moveColumnActual(this.moving, this.toCol, this.toColAfter);
			}

			this.moving = false;
			this.toCol = false;
			this.toColAfter = false;
			
			if(!this.touchMove){
				document.body.removeEventListener("mousemove", this.moveHover);
				document.body.removeEventListener("mouseup", this.endMove);
			}
		}
	}
	
	moveHover(e){
		var columnHolder = this.table.columnManager.getContentsElement(),
		scrollLeft = columnHolder.scrollLeft,
		xPos = ((this.touchMove ? e.touches[0].pageX : e.pageX) - Helpers.elOffset(columnHolder).left) + scrollLeft,
		scrollPos;
		
		this.hoverElement.style.left = (xPos - this.startX) + "px";
		
		if(xPos - scrollLeft < this.autoScrollMargin){
			if(!this.autoScrollTimeout){
				this.autoScrollTimeout = setTimeout(() => {
					scrollPos = Math.max(0,scrollLeft-5);
					this.table.rowManager.getElement().scrollLeft = scrollPos;
					this.autoScrollTimeout = false;
				}, 1);
			}
		}
		
		if(scrollLeft + columnHolder.clientWidth - xPos < this.autoScrollMargin){
			if(!this.autoScrollTimeout){
				this.autoScrollTimeout = setTimeout(() => {
					scrollPos = Math.min(columnHolder.clientWidth, scrollLeft+5);
					this.table.rowManager.getElement().scrollLeft = scrollPos;
					this.autoScrollTimeout = false;
				}, 1);
			}
		}
	}

	/////////////// Column Tree Relocation Drag (movableColumnGroups) ///////////////

	//bind tree dragging to a column or column group header
	initializeTreeColumn(column){
		var config = {},
		colEl = column.getElement();

		//groups and leaves can be dragged, frozen or row header subtrees cannot
		if(!this.table.columnManager._subtreeBlocksRelocation(column)){
			colEl.addEventListener("mousedown", (e) => {
				//only the column whose own header was pressed starts a drag,
				//group headers ignore presses that landed on a child column
				if(this._leftButton(e) && this._columnElementFromEvent(e) === colEl){
					this.checkTimeout = setTimeout(() => {
						this.startTreeMove(e, column);
					}, this.checkPeriod);
				}
			});

			colEl.addEventListener("mouseup", (e) => {
				if(this._leftButton(e) && this.checkTimeout){
					clearTimeout(this.checkTimeout);
				}
			});
		}

		column.modules.moveColumn = config;
	}

	_leftButton(e){
		return e.which ? e.which === 1 : e.button === 0;
	}

	_eventX(e){
		return typeof e.clientX === "number" ? e.clientX : (e.pageX || 0);
	}

	//find the innermost column header element an event landed on
	_columnElementFromEvent(e){
		var headersEl = this.table.columnManager.getHeadersElement(),
		el = e.target;

		while(el && el !== headersEl){
			if(el.classList && el.classList.contains("tabulator-col")){
				return headersEl.contains(el) ? el : false;
			}

			el = el.parentNode;
		}

		return false;
	}

	//find the column that owns a header element
	_columnByElement(element){
		var found = false,
		walk = (columns) => {
			columns.forEach((column) => {
				if(found){
					return;
				}

				if(column.getElement() === element){
					found = column;
				}else if(column.isGroup){
					walk(column.columns);
				}
			});
		};

		walk(this.table.columnManager.columns);

		return found;
	}

	//drop placement offered by a position within a target header
	_placementForEvent(column, element, x){
		var rect = element.getBoundingClientRect(),
		relX = x - rect.left,
		width = rect.width || column.getWidth();

		if(column.isGroup){
			//group titles offer before, inside and after zones in thirds
			if(relX < width / 3){
				return "before";
			}else if(relX < (width / 3) * 2){
				return "inside";
			}else{
				return "after";
			}
		}else{
			//leaf headers split at the midpoint
			return relX < width / 2 ? "before" : "after";
		}
	}

	startTreeMove(e, column){
		var element = column.getElement(),
		headerElement = this.table.columnManager.getContentsElement();

		//Prevent moving columns when range selection is active
		if(this.table.modules.selectRange && this.table.modules.selectRange.columnSelection){
			if(this.table.modules.selectRange.mousedown && this.table.modules.selectRange.selecting === "column"){
				return;
			}
		}

		this.treeMoving = column;
		this.treeDrop = null;
		this.startX = this._eventX(e) - element.getBoundingClientRect().left;

		this.table.element.classList.add("tabulator-block-select");

		//create the floating copy, the actual column tree is left untouched
		this.hoverElement = element.cloneNode(true);
		this.hoverElement.classList.add("tabulator-moving");

		headerElement.appendChild(this.hoverElement);

		this.hoverElement.style.left = "0";
		this.hoverElement.style.bottom = (headerElement.clientHeight - this.table.columnManager.getHeadersElement().offsetHeight) + "px";

		//create the drop position marker
		this.dropMarker = document.createElement("div");
		this.dropMarker.classList.add("tabulator-col-tree-drop-marker");

		document.addEventListener("mousemove", this.treeMoveHover);
		document.addEventListener("mouseup", this.endTreeMove);
		document.addEventListener("keydown", this.keyTreeMove);

		this.treeMoveHover(e);

		this.dispatch("column-moving", e, this.treeMoving);
	}

	treeMoveHover(e){
		var x = this._eventX(e),
		targetEl, toColumn, placement,
		drop = null;

		if(this.hoverElement){
			this.hoverElement.style.left = (x - this.startX) + "px";
		}

		targetEl = this._columnElementFromEvent(e);

		if(targetEl){
			toColumn = this._columnByElement(targetEl);

			if(toColumn){
				placement = this._placementForEvent(toColumn, targetEl, x);

				if(placement && this.table.columnManager.canRelocateColumn(this.treeMoving, toColumn, placement)){
					drop = {column: toColumn, placement: placement};
				}
			}
		}

		this.treeDrop = drop;

		this._updateDropMarker(drop);
	}

	_updateDropMarker(drop){
		var marker = this.dropMarker,
		targetEl;

		if(!marker){
			return;
		}

		if(this.dropInsideEl){
			this.dropInsideEl.classList.remove("tabulator-col-group-drop-inside");
			this.dropInsideEl = null;
		}

		marker.classList.remove("tabulator-col-tree-drop-before", "tabulator-col-tree-drop-after", "tabulator-col-tree-drop-inside");

		if(!drop){
			if(marker.parentNode){
				marker.parentNode.removeChild(marker);
			}

			return;
		}

		targetEl = drop.column.getElement();

		marker.classList.add("tabulator-col-tree-drop-" + drop.placement);
		marker.style.height = targetEl.offsetHeight + "px";

		if(drop.placement === "inside"){
			drop.column.getGroupElement().appendChild(marker);
			targetEl.classList.add("tabulator-col-group-drop-inside");
			this.dropInsideEl = targetEl;
		}else if(drop.placement === "after"){
			targetEl.parentNode.insertBefore(marker, targetEl.nextSibling);
		}else{
			targetEl.parentNode.insertBefore(marker, targetEl);
		}
	}

	endTreeMove(e){
		var drop, moving;

		if(!this._leftButton(e)){
			return;
		}

		drop = this.treeDrop;
		moving = this.treeMoving;

		this.cleanupTreeDrag();

		//the column tree only changes on a valid release inside the table
		if(drop && this.table.element.contains(e.target)){
			this.table.columnManager.relocateColumn(moving, drop.column, drop.placement);
		}

		this._suppressNextClick();
	}

	keyTreeMove(e){
		if(e.key === "Escape" || e.keyCode === 27){
			this.cleanupTreeDrag();
			this._suppressNextClick();
		}
	}

	cleanupTreeDrag(){
		document.removeEventListener("mousemove", this.treeMoveHover);
		document.removeEventListener("mouseup", this.endTreeMove);
		document.removeEventListener("keydown", this.keyTreeMove);

		if(this.hoverElement && this.hoverElement.parentNode){
			this.hoverElement.parentNode.removeChild(this.hoverElement);
		}

		this.hoverElement = false;

		if(this.dropMarker){
			if(this.dropMarker.parentNode){
				this.dropMarker.parentNode.removeChild(this.dropMarker);
			}

			this.dropMarker = null;
		}

		if(this.dropInsideEl){
			this.dropInsideEl.classList.remove("tabulator-col-group-drop-inside");
			this.dropInsideEl = null;
		}

		this.table.element.classList.remove("tabulator-block-select");

		this.treeMoving = false;
		this.treeDrop = null;
	}

	_suppressNextClick(){
		this.suppressClick = true;

		clearTimeout(this.suppressClickTimeout);

		this.suppressClickTimeout = setTimeout(() => {
			this.suppressClick = false;
		}, 100);
	}
}