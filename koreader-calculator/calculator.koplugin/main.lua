--[[--
Calculator plugin for KOReader - Paperwhite 11th gen
Buttons: 0-9, + - C =  (addition/subtraction)
Based on KOReader ButtonDialog
--]]--
local Dispatcher = require("dispatcher")
local UIManager = require("ui/uimanager")
local WidgetContainer = require("ui/widget/container/widgetcontainer")
local ButtonDialog = require("ui/widget/buttondialog")
local InfoMessage = require("ui/widget/infomessage")
local _ = require("gettext")

local Calculator = WidgetContainer:extend{
    name = "calculator",
    is_doc_only = false,
    -- state
    display = "0",
    stored = nil,
    pending = nil,
    new_input = true,
}

function Calculator:onDispatcherRegisterActions()
    Dispatcher:registerAction("calculator", {category="none", event="ShowCalculator", title=_("Calculator"), general=true})
end

function Calculator:init()
    self:onDispatcherRegisterActions()
    self.ui.menu:registerToMainMenu(self)
end

function Calculator:addToMainMenu(menu_items)
    menu_items.calculator = {
        text = _("Calculator"),
        sorting_hint = "tools",
        callback = function() self:showCalculator() end,
    }
    -- also add to main for visibility if tools not found
    menu_items.calculator_main = {
        text = _("Calculator (Tools)"),
        sorting_hint = "more_tools",
        callback = function() self:showCalculator() end,
    }
end

function Calculator:handleDigit(d)
    if self.new_input or self.display == "0" then
        self.display = d
        self.new_input = false
    else
        if #self.display < 12 then
            self.display = self.display .. d
        end
    end
end

function Calculator:handleClear()
    self.display = "0"
    self.stored = nil
    self.pending = nil
    self.new_input = true
end

function Calculator:handleOp(op)
    local v = tonumber(self.display) or 0
    if self.stored == nil then
        self.stored = v
    elseif not self.new_input then
        if self.pending == "+" then self.stored = self.stored + v
        elseif self.pending == "-" then self.stored = self.stored - v end
        self.display = self:formatNum(self.stored)
    end
    self.pending = op
    self.new_input = true
end

function Calculator:handleEquals()
    if self.stored == nil or not self.pending then return end
    local v = tonumber(self.display) or 0
    local r = self.stored
    if self.pending == "+" then r = self.stored + v
    elseif self.pending == "-" then r = self.stored - v end
    self.display = self:formatNum(r)
    self.stored = r
    self.new_input = true
end

function Calculator:formatNum(n)
    if n == math.floor(n) then
        return string.format("%d", n)
    else
        return string.format("%.8g", n)
    end
end

function Calculator:showCalculator()
    -- Close previous if open
    if self.dialog then
        UIManager:close(self.dialog)
    end
    local title = "  " .. self.display .. "  "
    -- Use ButtonDialog with title as display
    self.dialog = ButtonDialog:new{
        title = title,
        title_align = "right",
        buttons = {
            {
                {text="7", callback=function() self:handleDigit("7"); self:showCalculator() end},
                {text="8", callback=function() self:handleDigit("8"); self:showCalculator() end},
                {text="9", callback=function() self:handleDigit("9"); self:showCalculator() end},
                {text="+", callback=function() self:handleOp("+"); self:showCalculator() end},
            },
            {
                {text="4", callback=function() self:handleDigit("4"); self:showCalculator() end},
                {text="5", callback=function() self:handleDigit("5"); self:showCalculator() end},
                {text="6", callback=function() self:handleDigit("6"); self:showCalculator() end},
                {text="-", callback=function() self:handleOp("-"); self:showCalculator() end},
            },
            {
                {text="1", callback=function() self:handleDigit("1"); self:showCalculator() end},
                {text="2", callback=function() self:handleDigit("2"); self:showCalculator() end},
                {text="3", callback=function() self:handleDigit("3"); self:showCalculator() end},
                {text="C", callback=function() self:handleClear(); self:showCalculator() end},
            },
            {
                {text="0", callback=function() self:handleDigit("0"); self:showCalculator() end},
                {text="=", callback=function() self:handleEquals(); self:showCalculator() end},
                {text="Close", callback=function() UIManager:close(self.dialog); self.dialog=nil end},
            },
        },
    }
    UIManager:show(self.dialog)
end

function Calculator:onShowCalculator()
    self:showCalculator()
end

return Calculator
